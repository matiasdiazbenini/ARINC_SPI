#include <stdio.h>
#include <stdint.h>
#include <stdbool.h>
#include "pico/stdlib.h"
#include "hardware/clocks.h"
#include "hardware/pio.h"
#include "hardware/regs/pio.h"
#include "bus/bus.h"
#include "bus/mil1553_rx.h"
#include "bus/mil1553_tx.h"
#define TEST_TRANSACTIONS 264u
#define RT_ADDRESS 7u
#define BROADCAST_ADDRESS 31u
#define EXPECTED_REPLIES 60u
#define EXPECTED_FOREIGN 18u
#define EXPECTED_BROADCAST 11u
#define EXPECTED_MC2 47u
#define EXPECTED_MC18 86u
#define MODE_TRANSMIT_LAST_COMMAND 18u
#define MODE_TRANSMIT_STATUS 2u
#define MODE_RESET_RT 8u
#define EXPECTED_MC8 9u
#define MODE_SELF_TEST 3u
#define MODE_TRANSMIT_BIT 19u
#define EXPECTED_MC3 7u
#define EXPECTED_MC19 14u
#define MODE_SYNC 1u
#define MODE_SYNC_DATA 17u
#define EXPECTED_MC1 6u
#define EXPECTED_MC17 6u
#define SYNC_PROBE_SA 29u
#define SYNC_PROBE_WC 3u
#define EXPECTED_PROBES 14u
/* BCR en palabra STATUS (bit 15 en numeracion temporal). */
#define STATUS_BCR_MASK (1u << 4)
#define FOREIGN_GUARD_US 2000u
_Static_assert(RT_ADDRESS <= 30u, "RT individual 0..30");
#define MAX_WC 32u
#define RESPONSE_DELAY_US 8u
#define RX_TIMEOUT_US 1000ull
#define TEST_END_SILENCE_US 1500000ull
#define DIAG_CAPACITY 128u
#define RXSTALL_MASK (1u << (PIO_FDEBUG_RXSTALL_LSB+1u))
/* Permutacion de referencia para construir mascaras de posicion. */
static inline uint16_t test_data_word(unsigned tr, unsigned wc, unsigned pos)
{
    uint32_t index = tr * 528u + (wc * (wc - 1u)) / 2u + pos;
    uint16_t x = (uint16_t)(index * 40503u + 0xBEEFu);
    x ^= (uint16_t)(x >> 7);
    x ^= (uint16_t)(x << 9);
    x ^= (uint16_t)(x >> 8);
    return x;
}

static inline uint16_t position_mask(unsigned tr, unsigned wc, unsigned pos)
{
    return test_data_word(tr,wc,pos) ^ test_data_word(tr,wc,0u);
}

/* occurrence = repeticiones previas de este par TR/WC (todas las SA) en el transmisor.
 * Semillas distintas para las 64 combinaciones durante 1024 ciclos.
 * No se exige este contador en ningun receptor. */
static inline uint16_t make_seed(unsigned tr, unsigned wc, uint32_t occurrence)
{
    uint32_t index = 64u * occurrence + 2u * (wc - 1u) + tr;
    uint16_t x = (uint16_t)(index * 40503u + 0xBEEFu);
    x ^= (uint16_t)(x >> 7);
    x ^= (uint16_t)(x << 9);
    x ^= (uint16_t)(x >> 8);
    return x;
}

/* FNV-1a 64: COMMAND, cantidad DATA observada, DATA en orden.
 * Cada uint16 se incorpora LSB primero. Solo fuera del camino critico. */
static uint64_t signatures[2] = {UINT64_C(14695981039346656037), UINT64_C(14695981039346656037)};
static uint32_t signature_messages[2], signature_words[2];
static inline uint64_t hash_word(uint64_t h, uint16_t w)
{
    h = (h ^ (uint8_t)w) * UINT64_C(1099511628211);
    return (h ^ (uint8_t)(w >> 8)) * UINT64_C(1099511628211);
}
static void signature_add(unsigned tr, uint16_t command, const uint16_t *data, unsigned count)
{
    uint64_t h = hash_word(signatures[tr],command);
    h = hash_word(h,(uint16_t)count);
    for (unsigned i=0; i<count; i++) h=hash_word(h,data[i]);
    signatures[tr]=h;
    signature_messages[tr]++;
    signature_words[tr]+=count;
}
static void signature_print(void)
{
    for (unsigned tr=0; tr<2u; tr++)
        printf("FIRMA %s | MSG=%lu | DATA=%lu | FNV64=%016llX\n",
            tr?"RT->BC":"BC->RT",(unsigned long)signature_messages[tr],
            (unsigned long)signature_words[tr],(unsigned long long)signatures[tr]);
}


/* Cobertura exacta por SA, WC y direccion. Memoria fija: 15360 bytes.
 * Actualizar solamente al finalizar cada mensaje (incluidos timeouts). */
static uint32_t sa_started[2][30][32];
static uint32_t sa_ok[2][30][32];
static void sa_record(unsigned tr, unsigned sa, unsigned wc, bool valid)
{
    if (tr > 1u || sa < 1u || sa > 30u || wc < 1u || wc > 32u) return;
    sa_started[tr][sa-1u][wc-1u]++;
    if (valid) sa_ok[tr][sa-1u][wc-1u]++;
}
static void __attribute__((unused)) sa_print(void)
{
    unsigned covered=0u, all_ok=0u;
    printf("\n--- COBERTURA SA (OK / iniciadas) ---\nSA | BC->RT | RT->BC\n");
    for (unsigned a=0; a<30u; a++) {
        uint32_t n[2]={0}, k[2]={0};
        for (unsigned t=0; t<2u; t++) for (unsigned w=0; w<32u; w++) {
            uint32_t started=sa_started[t][a][w], ok=sa_ok[t][a][w];
            n[t]+=started; k[t]+=ok;
            if (started) covered++;
            if (started && started==ok) all_ok++;
        }
        printf("%2u | %lu/%lu | %lu/%lu\n", a+1u,
            (unsigned long)k[0],(unsigned long)n[0],(unsigned long)k[1],(unsigned long)n[1]);
    }
    printf("Combinaciones SA/WC/TR observadas: %u/1920\n",covered);
    printf("Combinaciones SA/WC/TR sin fallos: %u/1920\n",all_ok);
    printf("\n--- MATRIZ SA/WC (OK / iniciadas) ---\nSA WC | BC->RT | RT->BC\n");
    for (unsigned a=0; a<30u; a++) for (unsigned w=0; w<32u; w++)
        printf("%2u %2u | %lu/%lu | %lu/%lu\n",a+1u,w+1u,
            (unsigned long)sa_ok[0][a][w],(unsigned long)sa_started[0][a][w],
            (unsigned long)sa_ok[1][a][w],(unsigned long)sa_started[1][a][w]);
}

/* Generar antes del ensayo para mantener liviano el camino critico. */
static uint16_t test_patterns[2][MAX_WC][MAX_WC];
static uint16_t next_tx[MAX_WC][MAX_WC];
static void prepare_next_tx(unsigned wc,uint32_t occurrence){
    uint16_t seed=make_seed(1u,wc,occurrence);
    for(unsigned i=0;i<wc;i++)next_tx[wc-1u][i]=seed^test_patterns[1][wc-1u][i];
}
static void prepare_test_patterns(void)
{
    for (unsigned tr=0; tr<2u; tr++)
        for (unsigned wc=1; wc<=MAX_WC; wc++)
            for (unsigned i=0; i<wc; i++)
                test_patterns[tr][wc-1u][i] = position_mask(tr,wc,i);
    for(unsigned wc=1;wc<=MAX_WC;wc++)prepare_next_tx(wc,0u);
}

typedef struct {uint32_t tx,wc,count,first_us,max_poll,max_read,max_fifo,pc,fifo_end;bool valid,timeout,stall;uint16_t words[MAX_WC];bool parity[MAX_WC];} diag_t;
static diag_t active,saved[DIAG_CAPACITY];
static uint32_t saved_count,dropped,stall_count,max_fifo,max_poll,max_read;
static uint64_t cmd_us,last_poll,last_read;
static uint32_t max32(uint32_t a,uint32_t b){return a>b?a:b;}
static void decode(uint32_t e,uint16_t *w,bool *p){uint32_t a=e&MIL1553_RX_PAYLOAD_MASK;*w=(uint16_t)((a>>MIL1553_RX_WORD_SHIFT)&MIL1553_RX_WORD_MASK);*p=(a&MIL1553_RX_PARITY_MASK)==bus_compute_odd_parity(*w);}
static void diag_start(uint32_t tx,unsigned wc,uint64_t now){active.tx=tx;active.wc=wc;active.count=active.first_us=active.max_poll=active.max_read=active.max_fifo=0;cmd_us=last_poll=now;last_read=0;}
static void diag_poll(uint64_t now){active.max_poll=max32(active.max_poll,(uint32_t)(now-last_poll));last_poll=now;active.max_fifo=max32(active.max_fifo,pio_sm_get_rx_fifo_level(pio1,1u));}
static void diag_word(uint16_t w,bool p,uint64_t now){unsigned i=active.count;if(!i)active.first_us=(uint32_t)(now-cmd_us);else active.max_read=max32(active.max_read,(uint32_t)(now-last_read));last_read=now;if(i<MAX_WC){active.words[i]=w;active.parity[i]=p;}active.count++;}
static void diag_end(bool valid,bool timeout){
    active.valid=valid;active.timeout=timeout;active.stall=(pio1->fdebug&RXSTALL_MASK)!=0;
    active.pc=pio_sm_get_pc(pio1,1u);active.fifo_end=pio_sm_get_rx_fifo_level(pio1,1u);
    if(active.stall)stall_count++;
    max_fifo=max32(max_fifo,active.max_fifo);max_poll=max32(max_poll,active.max_poll);max_read=max32(max_read,active.max_read);
    if(active.tx<=128 || !valid){if(saved_count<DIAG_CAPACITY)saved[saved_count++]=active;else dropped++;}
}
static void print_diag(const diag_t *d){
    printf("\nRT RX TX local %lu | %s | DATA %lu/%lu | Timeout=%s\n",(unsigned long)d->tx,d->valid?"OK":"BAD",(unsigned long)d->count,(unsigned long)d->wc,d->timeout?"SI":"NO");
    printf("RX1=%lu us | Poll max=%lu us | Lectura max=%lu us | FIFO max=%lu/8 | RXSTALL=%s | PC=%lu | FIFO cierre=%lu\n",(unsigned long)d->first_us,(unsigned long)d->max_poll,(unsigned long)d->max_read,(unsigned long)d->max_fifo,d->stall?"SI":"NO",(unsigned long)d->pc,(unsigned long)d->fifo_end);
    for(unsigned i=0;i<d->count && i<MAX_WC;i++)printf("DATA%02u RX=0x%04X ESP=0x%04X PAR=%s\n",i+1,(unsigned)d->words[i],(unsigned)(d->words[0]^test_patterns[0][d->wc-1u][i]),d->parity[i]?"OK":"ERROR");
}
/* Arranque por USB: no habilitar el PIO antes de alimentar las tres Pico.
 * La PC envia I para inicializar. Solo BC espera S para arrancar el ensayo.
 * Sin comandos por el USB no hay trafico de prueba.
 * Se conservan las primeras 189 y se agregan 42 para MC1/MC17. */
static void esperar_orden_usb(int orden)
{
    for (;;) {
        printf("ARRANQUE RT ESPERA %c\n", orden);
        if (getchar_timeout_us(500000u) == orden) return;
    }
}

/* Referencia de aplicacion (ms) y origen monotono local (us).
 * MC1 carga cero; MC17 carga los 16 bits recibidos. El reloj logico
 * equivale a REF*1000 + (time_us_64()-EPOCH_US). No se ajusta reloj HW.
 * SA29/WC3 permite consultar REF, GENERACION, MODO para verificar el estado. */
typedef struct {uint16_t ref,gen,mode;uint64_t epoch;} sync_clock_t;
typedef struct {uint32_t tx;sync_clock_t clock;} sync_apply_record_t;
typedef struct {uint32_t tx;sync_clock_t clock;uint64_t elapsed;} sync_probe_record_t;
static sync_apply_record_t sync_applies[TEST_TRANSACTIONS];
static sync_probe_record_t sync_probes[TEST_TRANSACTIONS];
static unsigned sync_apply_count,sync_probe_count;
static void sync_apply(sync_clock_t *clock,uint16_t ref,uint16_t mode,uint64_t epoch,uint32_t tx)
{
    clock->ref=ref;clock->gen++;clock->mode=mode;clock->epoch=epoch;
    if(sync_apply_count<TEST_TRANSACTIONS)
        sync_applies[sync_apply_count++]=(sync_apply_record_t){tx,*clock};
}
/* BIT de aplicacion, no es una prueba analogica del bus ni un loopback PIO.
 * 15: prueba ejecutada; 14: error paridad; 13: error COMMAND/STATUS;
 * 12: error tabla de datos; 11: error memoria de prueba; 10..8 reservados;
 * 7..0: generacion del BIT local (modulo 256). Cero tras arranque/MC8.
 * Ejecutar despues de transmitir STATUS en MC3 individual; 100 ms de
 * intervalo del banco permiten completar la rutina fuera del camino critico. */
#define BIT_DONE_MASK    0x8000u
#define BIT_FAILURE_MASK 0x7800u
typedef struct {uint32_t tx;uint16_t word,gen;uint32_t duration_us;} bit_record_t;
static bit_record_t bit_records[TEST_TRANSACTIONS];
static unsigned bit_count,bit_fail,bit_slow;
static uint16_t execute_bit(uint8_t generation)
{
    uint16_t result=(uint16_t)(BIT_DONE_MASK|generation);
    if(bus_compute_odd_parity(0x0000u)!=1u ||
       bus_compute_odd_parity(0xFFFFu)!=1u ||
       bus_compute_odd_parity(0x0001u)!=0u ||
       bus_compute_odd_parity(0x5555u)!=1u ||
       bus_compute_odd_parity(0x8000u)!=0u)result|=0x4000u;

    const uint16_t c=BUS_1553_CMD_MAKE(7u,1u,31u,19u);
    if(c!=0x3FF3u || BUS_1553_CMD_RT(c)!=7u || BUS_1553_CMD_TR(c)!=1u ||
       BUS_1553_CMD_SUB(c)!=31u || BUS_1553_CMD_WC(c)!=19u ||
       BUS_1553_CMD_MAKE(31u,1u,0u,3u)!=0xFC03u ||
       BUS_1553_STATUS_MAKE(7u,false)!=0x3800u ||
       BUS_1553_STATUS_MAKE(7u,true)!=0x3C00u)result|=0x2000u;

    if(test_patterns[0][31][31]!=0x7958u || test_patterns[1][31][31]!=0xD316u ||
       test_patterns[0][7][7]!=0xD08Eu || test_patterns[1][7][7]!=0x5E06u)
        result|=0x1000u;
    for(unsigned tr=0;tr<2u;tr++)for(unsigned wc=1;wc<=MAX_WC;wc++)
        for(unsigned i=0;i<wc;i++)
            if(test_patterns[tr][wc-1u][i]!=position_mask(tr,wc,i))result|=0x1000u;

    /* Sonda acotada: solo 16 celdas de RAM privada, patron y complemento.
     * Volatile evita que el compilador elimine escrituras y lecturas. */
    volatile uint16_t scratch[16];
    for(unsigned i=0;i<16u;i++)scratch[i]=(uint16_t)(0xA55Au^(i*0x1111u));
    for(unsigned i=0;i<16u;i++){
        if(scratch[i]!=(uint16_t)(0xA55Au^(i*0x1111u)))result|=0x0800u;
        scratch[i]=(uint16_t)~(0xA55Au^(i*0x1111u));
    }
    for(unsigned i=0;i<16u;i++)
        if(scratch[i]!=(uint16_t)~(0xA55Au^(i*0x1111u)))result|=0x0800u;
    return result;
}

int main(void){
    set_sys_clock_khz(120000,true);stdio_init_all();
    esperar_orden_usb('I');
    prepare_test_patterns();sleep_ms(1000);
    mil1553_rx_init();mil1553_tx_init();mil1553_rx_clear();pio1->fdebug=RXSTALL_MASK;
    const uint16_t status_ok=BUS_1553_STATUS_MAKE(RT_ADDRESS,false),status_error=BUS_1553_STATUS_MAKE(RT_ADDRESS,true);
    uint32_t started[2]={0},completed[2]={0},ok[2]={0},status_sent[2]={0};
    uint32_t cmd_received=0,cmd_parity_err=0,cmd_unexpected=0,rx_data=0,correct_data=0,data_mismatch=0,data_parity_err=0,tx_data=0,timeouts=0,sequence_errors=0,status_error_sent=0;
    uint32_t expected_rx=0,expected_tx=0,coverage[2][MAX_WC]={0},coverage_ok[2][MAX_WC]={0};
    uint32_t foreign_ignored=0;
    uint32_t broadcast_started=0,broadcast_ok=0,broadcast_words=0,broadcast_bad=0;
    uint32_t bcr_set=0,bcr_cleared=0;
    uint32_t tx_occurrence[MAX_WC]={0},session_tx=0;
    sync_clock_t sync_clock={0};
    uint8_t bit_generation=0u;
    uint16_t bit_word=0u;
    uint32_t mc3_individual=0,mc3_broadcast=0,mc3_foreign=0;
    uint32_t mc19_individual=0,mc19_foreign=0,mc19_data_sent=0;
    bool sync_pending=false;
    uint16_t sync_command=0u;
    uint32_t mc1_individual=0,mc1_broadcast=0,mc1_foreign=0;
    uint32_t mc17_individual=0,mc17_broadcast=0,mc17_foreign=0,sync_fail=0;
    uint32_t mc8_individual=0,mc8_broadcast=0,mc8_foreign=0,mc8_reset_ok=0,mc8_slow=0;
    typedef struct {uint32_t tx,previous,duration_us;} reset_record_t;
    static reset_record_t reset_records[TEST_TRANSACTIONS];
    unsigned reset_saved=0;
    /* STATUS latched: MC2 devuelve el estado anterior sin modificarlo. */
    uint16_t status_latched=status_ok;
    uint16_t last_command=0u; /* Sin COMMAND previo valido, valor inicial del banco. */
    uint32_t mc2_seen=0,mc2_status_sent=0,mc2_bcr0=0,mc2_bcr1=0,mc2_sa0=0,mc2_sa31=0;
    /* Diferir logs de mode codes, sin printf en el camino de tiempo critico. */
    typedef struct {uint32_t tx;uint16_t cmd,status,last,n_data;} mode_record_t;
    static mode_record_t mode_records[TEST_TRANSACTIONS];
    unsigned mode_saved=0;
    uint32_t mc18_seen=0,mc18_status_sent=0,mc18_data_sent=0,mc18_bcr0=0,mc18_bcr1=0,mc18_sa0=0,mc18_sa31=0;
    bool rx_broadcast=false;
    const uint16_t *pattern=NULL;
    uint16_t seed=0u,rx_command=0u;
    unsigned position=0,wc=0;bool receiving=false,valid=true,test_started=false,report_done=false;
    uint64_t last_word=time_us_64(),last_activity=last_word;
    printf("\nRT - TEST MC3 MC19 BIT / MC1 MC17 SYNC / MC8 / MC18 / MC2 / BROADCAST\nTransacciones: %u\nRT=%u SA=1..30 WC=1..32; MC3/MC19/MC1/MC17/MC2/MC18/MC8 SA=0/31\n",TEST_TRANSACTIONS,RT_ADDRESS);
    printf("ARRANQUE RT ARMADO\n");
    while(true){
        uint64_t now=time_us_64();
        if(receiving)diag_poll(now);
        if(mil1553_rx_available()){
            uint32_t e=mil1553_rx_get(),type=e&MIL1553_RX_TYPE_MASK;uint16_t w;bool p;decode(e,&w,&p);
            test_started=true;last_activity=now;
            if(sync_pending){
                /* MC17: esperar la DATA antes de modificar el reloj.
                 * Si falta o no valida paridad/secuencia, no aplicar ni responder. */
                bool bcast=BUS_1553_CMD_RT(sync_command)==BROADCAST_ADDRESS;
                uint16_t reply=0u;
                bool good=type==MIL1553_RX_TYPE_DATA && p && !(pio1->fdebug&RXSTALL_MASK);
                if(good){
                    status_latched=status_ok|(bcast?STATUS_BCR_MASK:0u);
                    sync_apply(&sync_clock,w,MODE_SYNC_DATA,now,cmd_received);
                    if(bcast){bcr_set++;mc17_broadcast++;}
                    else{
                        reply=status_latched;
                        busy_wait_us_32(RESPONSE_DELAY_US);
                        mil1553_tx_send_word(BUS_1553_SYNC_CMD_STATUS,reply);
                        mil1553_tx_wait_idle();
                        mc17_individual++;
                    }
                }else{
                    sync_fail++;
                    status_latched=status_error;
                }
                if(mode_saved<TEST_TRANSACTIONS)
                    mode_records[mode_saved++]=(mode_record_t){cmd_received,sync_command,reply,
                        type==MIL1553_RX_TYPE_DATA?w:0u,type==MIL1553_RX_TYPE_DATA?1u:0u};
                sync_pending=false;
                mil1553_rx_clear();pio1->fdebug=RXSTALL_MASK;
                last_word=last_activity=time_us_64();
                continue;
            }
            if(!receiving){
                if(type!=MIL1553_RX_TYPE_CMD_STATUS)continue;
                cmd_received++;
                unsigned sa=BUS_1553_CMD_SUB(w);
                unsigned address=BUS_1553_CMD_RT(w);
                unsigned tr=BUS_1553_CMD_TR(w);
                bool broadcast=address==BROADCAST_ADDRESS;
                unsigned mc=BUS_1553_CMD_WC(w);
                /* MC1 y MC17: solo sus T/R correctos, SA0 o SA31. */
                if(p && (sa==0u||sa==31u) &&
                   ((mc==MODE_SYNC && tr==BUS_1553_TR_RT_TO_BC) ||
                    (mc==MODE_SYNC_DATA && tr==BUS_1553_TR_BC_TO_RT))){
                    if(address!=RT_ADDRESS && !broadcast){
                        /* Nunca aplicar referencias de otro RT. Consumir la
                         * ventana del comando completo (incluida DATA MC17). */
                        if(mc==MODE_SYNC)mc1_foreign++;else mc17_foreign++;
                        uint64_t until=time_us_64()+FOREIGN_GUARD_US;
                        while(time_us_64()<until){
                            if(mil1553_rx_available())(void)mil1553_rx_get();
                            tight_loop_contents();
                        }
                        mil1553_rx_clear();pio1->fdebug=RXSTALL_MASK;
                        if(mode_saved<TEST_TRANSACTIONS)
                            mode_records[mode_saved++]=(mode_record_t){cmd_received,w,0u,0u,0u};
                        last_word=last_activity=time_us_64();continue;
                    }
                    if(!broadcast && (status_latched&STATUS_BCR_MASK))bcr_cleared++;
                    last_command=w;
                    if(mc==MODE_SYNC_DATA){
                        /* Usar el receptor DATA ya armado por el COMMAND.
                         * No tocar FIFO ni rearmar antes de recibir DATA. */
                        sync_pending=true;sync_command=w;last_word=now;
                        continue;
                    }
                    status_latched=status_ok|(broadcast?STATUS_BCR_MASK:0u);
                    sync_apply(&sync_clock,0u,MODE_SYNC,now,cmd_received);
                    uint16_t reply=0u;
                    if(broadcast){bcr_set++;mc1_broadcast++;}
                    else{
                        reply=status_latched;
                        busy_wait_us_32(RESPONSE_DELAY_US);
                        mil1553_tx_send_word(BUS_1553_SYNC_CMD_STATUS,reply);
                        mil1553_tx_wait_idle();
                        mc1_individual++;
                    }
                    if(mode_saved<TEST_TRANSACTIONS)
                        mode_records[mode_saved++]=(mode_record_t){cmd_received,w,reply,0u,0u};
                    mil1553_rx_clear();pio1->fdebug=RXSTALL_MASK;
                    last_word=last_activity=time_us_64();continue;
                }
                /* MC3 individual/broadcast y MC19 individual. MC19 broadcast no es valido.
                 * MC3 responde antes del BIT; MC19 solo lee el ultimo resultado.
                 * MC2 y MC18 no modifican ni la generacion ni el BIT. */
                if(p && (sa==0u||sa==31u) && tr==BUS_1553_TR_RT_TO_BC &&
                   (mc==MODE_SELF_TEST || (mc==MODE_TRANSMIT_BIT&&!broadcast))){
                    uint16_t reply=0u,value=0u,n_data=0u;
                    if(address!=RT_ADDRESS&&!broadcast){
                        if(mc==MODE_SELF_TEST)mc3_foreign++;else mc19_foreign++;
                        uint64_t until=time_us_64()+FOREIGN_GUARD_US;
                        while(time_us_64()<until){
                            if(mil1553_rx_available())(void)mil1553_rx_get();
                            tight_loop_contents();
                        }
                        mil1553_rx_clear();pio1->fdebug=RXSTALL_MASK;
                    }else{
                        last_command=w;
                        if(broadcast){bcr_set++;status_latched=status_ok|STATUS_BCR_MASK;mc3_broadcast++;}
                        else{
                            if(status_latched&STATUS_BCR_MASK)bcr_cleared++;
                            status_latched=status_ok;
                            reply=status_ok;
                            if(mc==MODE_TRANSMIT_BIT){value=bit_word;n_data=1u;}
                            busy_wait_us_32(RESPONSE_DELAY_US);
                            mil1553_tx_send_word(BUS_1553_SYNC_CMD_STATUS,reply);
                            if(n_data)mil1553_tx_send_word(BUS_1553_SYNC_DATA,value);
                            mil1553_tx_wait_idle();
                            if(mc==MODE_SELF_TEST)mc3_individual++;
                            else{mc19_individual++;mc19_data_sent++;}
                        }
                        mil1553_rx_clear();pio1->fdebug=RXSTALL_MASK;
                        if(mc==MODE_SELF_TEST){
                            uint64_t bit_start=time_us_64();
                            bit_generation++;
                            bit_word=execute_bit(bit_generation);
                            uint32_t elapsed=(uint32_t)(time_us_64()-bit_start);
                            if(bit_word&BIT_FAILURE_MASK)bit_fail++;
                            if(elapsed>5000u)bit_slow++;
                            if(bit_count<TEST_TRANSACTIONS)
                                bit_records[bit_count++]=(bit_record_t){cmd_received,bit_word,bit_generation,elapsed};
                        }
                    }
                    if(mode_saved<TEST_TRANSACTIONS)
                        mode_records[mode_saved++]=(mode_record_t){cmd_received,w,reply,value,n_data};
                    last_word=last_activity=time_us_64();continue;
                }
                /* MC8 no lleva DATA. Individual: STATUS fresco antes del reset.
                 * Broadcast: sin STATUS, BCR=1. Ajeno: no cambiar estado.
                 * LAST conserva COMMAND valido; la sesion de aplicacion se reinicia.
                 * No reiniciar MCU, USB, PIO asignado ni contadores del ensayo. */
                if(p && (sa==0u || sa==31u) && tr==BUS_1553_TR_RT_TO_BC && mc==MODE_RESET_RT){
                    uint16_t reply=0u;
                    if(address==RT_ADDRESS || broadcast){
                        if(broadcast){
                            bcr_set++;mc8_broadcast++;
                        }else{
                            if(status_latched&STATUS_BCR_MASK)bcr_cleared++;
                            busy_wait_us_32(RESPONSE_DELAY_US);
                            reply=status_ok;
                            mil1553_tx_send_word(BUS_1553_SYNC_CMD_STATUS,reply);
                            mil1553_tx_wait_idle();
                            mc8_individual++;
                        }
                        uint64_t reset_start=time_us_64();
                        uint32_t prior=session_tx;
                        status_latched=status_ok|(broadcast?STATUS_BCR_MASK:0u);
                        last_command=w;
                        receiving=false;valid=true;rx_broadcast=false;
                        position=wc=0u;seed=rx_command=0u;pattern=NULL;
                        session_tx=0u;
                        sync_clock=(sync_clock_t){0};
                        bit_generation=0u;bit_word=0u;
                        for(unsigned k=0;k<MAX_WC;k++){
                            tx_occurrence[k]=0u;
                            prepare_next_tx(k+1u,0u);
                        }
                        mil1553_rx_clear();pio1->fdebug=RXSTALL_MASK;
                        uint32_t elapsed=(uint32_t)(time_us_64()-reset_start);
                        if(elapsed<=5000u)mc8_reset_ok++;else mc8_slow++;
                        if(reset_saved<TEST_TRANSACTIONS)
                            reset_records[reset_saved++]=(reset_record_t){cmd_received,prior,elapsed};
                    }else{
                        mc8_foreign++;
                        /* Igual que el filtro ajeno anterior: proteger contra
                         * una respuesta de otro RT, si lo hubiera en el banco. */
                        uint64_t until=time_us_64()+FOREIGN_GUARD_US;
                        while(time_us_64()<until){
                            if(mil1553_rx_available())(void)mil1553_rx_get();
                            tight_loop_contents();
                        }
                        mil1553_rx_clear();pio1->fdebug=RXSTALL_MASK;
                    }
                    if(mode_saved<TEST_TRANSACTIONS)
                        mode_records[mode_saved++]=(mode_record_t){cmd_received,w,reply,0u};
                    last_word=last_activity=time_us_64();
                    continue;
                }
                if(p && address!=RT_ADDRESS && !broadcast){
                    // Solo banco de prueba: descartar toda la transferencia ajena.
                    // 2 ms < intervalo BC 100 ms; no interpretar DATA como COMMAND.
                    foreign_ignored++;
                    uint64_t until=time_us_64()+FOREIGN_GUARD_US;
                    while(time_us_64()<until){
                        if(mil1553_rx_available())(void)mil1553_rx_get();
                        tight_loop_contents();
                    }
                    mil1553_rx_clear();pio1->fdebug=RXSTALL_MASK;
                    last_activity=time_us_64();continue;
                }
                /* MC2 y MC18 preservan el STATUS. MC2 es un COMMAND valido
                 * que se almacena; solo MC18 se excluye del registro LAST. */
                if(p && address==RT_ADDRESS && (sa==0u || sa==31u) &&
                   tr==BUS_1553_TR_RT_TO_BC &&
                   (mc==MODE_TRANSMIT_STATUS || mc==MODE_TRANSMIT_LAST_COMMAND)){
                    const uint16_t reply=status_latched;
                    const uint16_t previous=last_command;
                    const bool is18=mc==MODE_TRANSMIT_LAST_COMMAND;
                    busy_wait_us_32(RESPONSE_DELAY_US);
                    mil1553_tx_send_word(BUS_1553_SYNC_CMD_STATUS,reply);
                    if(is18)mil1553_tx_send_word(BUS_1553_SYNC_DATA,previous);
                    mil1553_tx_wait_idle();
                    if(is18){
                        mc18_seen++;mc18_status_sent++;mc18_data_sent++;
                        if(reply&STATUS_BCR_MASK)mc18_bcr1++;else mc18_bcr0++;
                        if(sa==0u)mc18_sa0++;else mc18_sa31++;
                    }else{
                        last_command=w;
                        mc2_seen++;mc2_status_sent++;
                        if(reply&STATUS_BCR_MASK)mc2_bcr1++;else mc2_bcr0++;
                        if(sa==0u)mc2_sa0++;else mc2_sa31++;
                    }
                    if(mode_saved<TEST_TRANSACTIONS)
                        mode_records[mode_saved++]=(mode_record_t){cmd_received,w,reply,previous};
                    mil1553_rx_clear();pio1->fdebug=RXSTALL_MASK;
                    last_word=last_activity=time_us_64();
                    continue;
                }
                if(!p || (address!=RT_ADDRESS && !broadcast) || sa==0u || sa==31u || (broadcast && tr!=BUS_1553_TR_BC_TO_RT)){
                    if(!p)cmd_parity_err++;else cmd_unexpected++;
                    mil1553_rx_clear();pio1->fdebug=RXSTALL_MASK;continue;
                }
                /* Un comando individual de datos valido reinicia BCR.
                 * MC2 se resolvio antes y conserva el STATUS. */
                if(!broadcast){
                    if(status_latched & STATUS_BCR_MASK)bcr_cleared++;
                    status_latched=status_ok;
                }
                last_command=w; /* COMMAND aceptado incluso si DATA falla luego. */
                wc=BUS_1553_CMD_WC(w);
                if(wc==0u)wc=MAX_WC;
                pattern=tr?next_tx[wc-1u]:test_patterns[0][wc-1u];
                coverage[tr][wc-1u]++;
                if(tr==BUS_1553_TR_RT_TO_BC){
                    const bool probe=sa==SYNC_PROBE_SA && wc==SYNC_PROBE_WC;
                    uint16_t app_data[3]={sync_clock.ref,sync_clock.gen,sync_clock.mode};
                    if(probe)pattern=app_data;
                    expected_tx+=wc;
                    started[1]++;
                    // Secuencia RT -> BC validada: STATUS y DATA continuos.
                    busy_wait_us_32(RESPONSE_DELAY_US);
                    mil1553_tx_send_word(BUS_1553_SYNC_CMD_STATUS,status_ok);
                    for(unsigned i=0;i<wc;i++)mil1553_tx_send_word(BUS_1553_SYNC_DATA,pattern[i]);
                    mil1553_tx_wait_idle();
                    status_sent[1]++;tx_data+=wc;completed[1]++;ok[1]++;coverage_ok[1][wc-1u]++;
                    mil1553_rx_clear();pio1->fdebug=RXSTALL_MASK;
                    sa_record(1u,sa,wc,true);
                    signature_add(1u,w,pattern,wc);
                    session_tx++;
                    if(probe){
                        uint64_t elapsed=sync_clock.mode?time_us_64()-sync_clock.epoch:0u;
                        if(sync_probe_count<TEST_TRANSACTIONS)
                            sync_probes[sync_probe_count++]=(sync_probe_record_t){cmd_received,sync_clock,elapsed};
                    }else prepare_next_tx(wc,++tx_occurrence[wc-1u]);
                    last_word=last_activity=time_us_64();
                }else{
                    started[0]++;expected_rx+=wc;position=0;valid=true;receiving=true;last_word=now;
                    rx_broadcast=broadcast;
                    if(rx_broadcast)broadcast_started++;
                    rx_command=w;
                    // No rearmar: SM1 ya recibe a partir de IRQ0 del COMMAND.
                    diag_start(started[0]+started[1],wc,now);
                }
                continue;
            }
            if(type!=MIL1553_RX_TYPE_DATA){sequence_errors++;valid=false;continue;}
            rx_data++;
            if(!p){data_parity_err++;valid=false;}
            if(position==0u)seed=w;
            uint16_t expected=seed^pattern[position];
            if(w!=expected){data_mismatch++;valid=false;}
            if(p && w==expected)correct_data++;
            diag_word(w,p,now);position++;last_word=now;
            if(position==wc){
                if(rx_broadcast){
                    /* Nunca transmitir STATUS por un broadcast, ni aun si DATA es invalido. */
                    if(pio1->fdebug & RXSTALL_MASK)valid=false;
                    broadcast_words+=position;
                    if(valid){
                        broadcast_ok++;
                        status_latched=status_ok | STATUS_BCR_MASK;
                        bcr_set++;
                    }else{
                        broadcast_bad++;
                        status_latched=status_error;
                    }
                }else{
                    status_latched=valid?status_ok:status_error;
                    busy_wait_us_32(RESPONSE_DELAY_US);
                    mil1553_tx_send_word(BUS_1553_SYNC_CMD_STATUS,status_latched);
                    mil1553_tx_wait_idle();status_sent[0]++;
                    if(!valid)status_error_sent++;
                }
                completed[0]++;
                if(valid){ok[0]++;coverage_ok[0][wc-1u]++;}
                diag_end(valid,false);
                mil1553_rx_clear();pio1->fdebug=RXSTALL_MASK;
                sa_record(0u,BUS_1553_CMD_SUB(rx_command),wc,valid);
                signature_add(0u,rx_command,active.words,position);
                receiving=false;position=0;last_word=last_activity=time_us_64();
            }
        }
        now=time_us_64();
        if(sync_pending && now-last_word>=RX_TIMEOUT_US){
            sync_fail++;status_latched=status_error;
            if(mode_saved<TEST_TRANSACTIONS)
                mode_records[mode_saved++]=(mode_record_t){cmd_received,sync_command,0u,0u,0u};
            sync_pending=false;
            mil1553_rx_clear();pio1->fdebug=RXSTALL_MASK;
            last_word=last_activity=time_us_64();
        }
        if(receiving && now-last_word>=RX_TIMEOUT_US){
            timeouts++;status_latched=status_error;if(rx_broadcast){broadcast_bad++;broadcast_words+=position;}diag_end(false,true);mil1553_rx_clear();pio1->fdebug=RXSTALL_MASK;
            sa_record(0u,BUS_1553_CMD_SUB(rx_command),wc,false);
            signature_add(0u,rx_command,active.words,position);
            receiving=false;position=0;last_word=last_activity=time_us_64();
        }
        if(test_started && !report_done && !receiving && !sync_pending && now>=last_activity && now-last_activity>=TEST_END_SILENCE_US){
            report_done=true;
            printf("\nRT - RESULTADO MC3 MC19 BIT / MC1 MC17 SYNC / MC8 / MC18 / MC2 / BROADCAST\n");
            for(unsigned tr=0;tr<2;tr++)printf("\n%s\nIniciadas: %lu\nCompletas: %lu\nOK: %lu\nBAD: %lu\nSTATUS enviados: %lu\n",tr?"RT -> BC":"BC -> RT",(unsigned long)started[tr],(unsigned long)completed[tr],(unsigned long)ok[tr],(unsigned long)(started[tr]-ok[tr]),(unsigned long)status_sent[tr]);
            printf("\nCMD recibidos: %lu\nCMD correctos: %lu\nCMD paridad error: %lu\nCMD inesperados: %lu\nDATA esperados RX: %lu\nDATA recibidos: %lu\nDATA compatibles (semilla: solo paridad): %lu\nDATA mismatch: %lu\nDATA paridad error: %lu\nDATA enviados: %lu\nTimeout DATA: %lu\nErrores secuencia: %lu\nSTATUS MSG_ERROR: %lu\n",(unsigned long)cmd_received,(unsigned long)(started[0]+started[1]+mc2_seen+mc18_seen+mc8_individual+mc8_broadcast+mc8_foreign+sync_apply_count+mc1_foreign+mc17_foreign+mc3_individual+mc3_broadcast+mc3_foreign+mc19_individual+mc19_foreign),(unsigned long)cmd_parity_err,(unsigned long)cmd_unexpected,(unsigned long)expected_rx,(unsigned long)rx_data,(unsigned long)correct_data,(unsigned long)data_mismatch,(unsigned long)data_parity_err,(unsigned long)tx_data,(unsigned long)timeouts,(unsigned long)sequence_errors,(unsigned long)status_error_sent);
            printf("DATA esperados TX (COMMAND aceptados): %lu\n",(unsigned long)expected_tx);
            printf("\n--- COBERTURA WC (OK / iniciadas) ---\nWC | BC->RT | RT->BC\n");
            for(unsigned i=0;i<MAX_WC;i++)printf("%2u | %lu/%lu | %lu/%lu\n",i+1,(unsigned long)coverage_ok[0][i],(unsigned long)coverage[0][i],(unsigned long)coverage_ok[1][i],(unsigned long)coverage[1][i]);
            printf("FIFO max: %lu/8 | RXSTALL TX: %lu | Max polling: %lu us | Max lectura: %lu us | Omitidos: %lu\n",(unsigned long)max_fifo,(unsigned long)stall_count,(unsigned long)max_poll,(unsigned long)max_read,(unsigned long)dropped);
            for(unsigned i=0;i<saved_count;i++)print_diag(&saved[i]);
            printf("COMMAND ajenos ignorados: %lu/%u\nCOMMAND propios OK locales: %lu/%u\nResultados conformes (locales): %lu/%u\n",(unsigned long)foreign_ignored,EXPECTED_FOREIGN,(unsigned long)(ok[0]+ok[1]-broadcast_ok),EXPECTED_REPLIES,(unsigned long)(foreign_ignored+ok[0]+ok[1]+mc2_status_sent+mc18_status_sent+mc8_reset_ok+mc8_foreign+sync_apply_count+mc1_foreign+mc17_foreign+mc3_individual+mc3_broadcast+mc3_foreign+mc19_individual+mc19_foreign),TEST_TRANSACTIONS);
            printf("Broadcast recibidos: %lu/%u\nBroadcast aceptados: %lu/%u\nBroadcast DATA recibidos: %lu\nBroadcast invalidos: %lu\n",(unsigned long)broadcast_started,EXPECTED_BROADCAST,(unsigned long)broadcast_ok,EXPECTED_BROADCAST,(unsigned long)broadcast_words,(unsigned long)broadcast_bad);
            printf("BCR activaciones: %lu\nBCR reinicios: %lu\nBCR final: %u\n",(unsigned long)bcr_set,(unsigned long)bcr_cleared,(status_latched & STATUS_BCR_MASK)?1u:0u);
            printf("MC2 recibidos: %lu/%u\nMC2 STATUS enviados: %lu/%u\nMC2 BCR=0 enviados: %lu\nMC2 BCR=1 enviados: %lu\nMC2 SA=0: %lu\nMC2 SA=31: %lu\n",
                   (unsigned long)mc2_seen,EXPECTED_MC2,(unsigned long)mc2_status_sent,EXPECTED_MC2,
                   (unsigned long)mc2_bcr0,(unsigned long)mc2_bcr1,(unsigned long)mc2_sa0,(unsigned long)mc2_sa31);
            printf("MC18 recibidos: %lu/%u\nMC18 STATUS enviados: %lu/%u\nMC18 DATA enviados: %lu/%u\nMC18 BCR=0 enviados: %lu\nMC18 BCR=1 enviados: %lu\nMC18 SA=0: %lu\nMC18 SA=31: %lu\n",
                   (unsigned long)mc18_seen,EXPECTED_MC18,(unsigned long)mc18_status_sent,EXPECTED_MC18,
                   (unsigned long)mc18_data_sent,EXPECTED_MC18,(unsigned long)mc18_bcr0,(unsigned long)mc18_bcr1,
                   (unsigned long)mc18_sa0,(unsigned long)mc18_sa31);
            printf("MC8 individuos respondidos: %lu/4\nMC8 broadcast ejecutados: %lu/3\nMC8 ajenos ignorados: %lu/2\nMC8 resets completados: %lu/7\nMC8 reset fuera de 5ms: %lu\n",
                   (unsigned long)mc8_individual,(unsigned long)mc8_broadcast,(unsigned long)mc8_foreign,(unsigned long)mc8_reset_ok,(unsigned long)mc8_slow);
            printf("MC1 individuales: %lu/2\nMC1 broadcast: %lu/2\nMC1 ajenos: %lu/2\nMC17 individuales: %lu/2\nMC17 broadcast: %lu/2\nMC17 ajenos: %lu/2\nMC17 DATA aceptados: %lu\nSYNC aplicadas: %u/8\nSYNC fallidas: %lu\nSYNC lecturas: %u/%u\n",
                   (unsigned long)mc1_individual,(unsigned long)mc1_broadcast,(unsigned long)mc1_foreign,
                   (unsigned long)mc17_individual,(unsigned long)mc17_broadcast,(unsigned long)mc17_foreign,
                   (unsigned long)(mc17_individual+mc17_broadcast),sync_apply_count,(unsigned long)sync_fail,sync_probe_count,EXPECTED_PROBES);
            printf("MC3 individuales: %lu/3\nMC3 broadcast: %lu/2\nMC3 ajenos: %lu/2\nMC19 individuales: %lu/12\nMC19 ajenos: %lu/2\nMC19 DATA enviados: %lu\nBIT ejecutados: %u/5\nBIT fallidos: %u\nBIT fuera de 5ms: %u\n",
                   (unsigned long)mc3_individual,(unsigned long)mc3_broadcast,(unsigned long)mc3_foreign,
                   (unsigned long)mc19_individual,(unsigned long)mc19_foreign,(unsigned long)mc19_data_sent,
                   bit_count,bit_fail,bit_slow);
            for(unsigned i=0;i<bit_count;i++)
                printf("BIT APPLY TX %lu | WORD=0x%04X | GEN=%u | DURACION_US=%lu\n",
                       (unsigned long)bit_records[i].tx,(unsigned)bit_records[i].word,
                       (unsigned)bit_records[i].gen,(unsigned long)bit_records[i].duration_us);
            for(unsigned i=0;i<sync_apply_count;i++){
                const sync_apply_record_t *r=&sync_applies[i];
                printf("SYNC APPLY TX %lu | MC=%u | REF=0x%04X | GEN=%u | EPOCH_US=%llu\n",
                       (unsigned long)r->tx,(unsigned)r->clock.mode,(unsigned)r->clock.ref,(unsigned)r->clock.gen,(unsigned long long)r->clock.epoch);
            }
            for(unsigned i=0;i<sync_probe_count;i++){
                const sync_probe_record_t *r=&sync_probes[i];
                printf("SYNC PROBE TX %lu | REF=0x%04X | GEN=%u | MC=%u | ELAPSED_US=%llu | ENVIADO\n",
                       (unsigned long)r->tx,(unsigned)r->clock.ref,(unsigned)r->clock.gen,(unsigned)r->clock.mode,(unsigned long long)r->elapsed);
            }
            for(unsigned i=0;i<reset_saved;i++)
                printf("MC8 RESET TX %lu | PREV_SESION=%lu | DURACION_US=%lu\n",
                       (unsigned long)reset_records[i].tx,(unsigned long)reset_records[i].previous,(unsigned long)reset_records[i].duration_us);
            for(unsigned i=0;i<mode_saved;i++){
                mode_record_t *r=&mode_records[i];
                if(BUS_1553_CMD_WC(r->cmd)==MODE_TRANSMIT_LAST_COMMAND)
                    printf("MC18 TX %lu | SA=%u | CMD=0x%04X | STATUS=0x%04X | BCR=%u | DATA=1 | LAST=0x%04X | ENVIADO\n",
                           (unsigned long)r->tx,(unsigned)BUS_1553_CMD_SUB(r->cmd),(unsigned)r->cmd,
                           (unsigned)r->status,(r->status&STATUS_BCR_MASK)?1u:0u,(unsigned)r->last);
                else if(BUS_1553_CMD_WC(r->cmd)==MODE_SYNC_DATA)
                    printf("MC17 TX %lu | SA=%u | CMD=0x%04X | STATUS=0x%04X | BCR=%u | DATA=%u | VALUE=0x%04X | %s\n",
                           (unsigned long)r->tx,(unsigned)BUS_1553_CMD_SUB(r->cmd),(unsigned)r->cmd,
                           (unsigned)r->status,(r->status&STATUS_BCR_MASK)?1u:0u,(unsigned)r->n_data,(unsigned)r->last,r->status?"ENVIADO":"SILENCIO");
                else if(BUS_1553_CMD_WC(r->cmd)==MODE_TRANSMIT_BIT)
                    printf("MC19 TX %lu | SA=%u | CMD=0x%04X | STATUS=0x%04X | BCR=%u | DATA=%u | BIT=0x%04X | %s\n",
                           (unsigned long)r->tx,(unsigned)BUS_1553_CMD_SUB(r->cmd),(unsigned)r->cmd,
                           (unsigned)r->status,(r->status&STATUS_BCR_MASK)?1u:0u,(unsigned)r->n_data,(unsigned)r->last,
                           r->status?"ENVIADO":"SILENCIO");
                else if(BUS_1553_CMD_WC(r->cmd)==MODE_RESET_RT || BUS_1553_CMD_WC(r->cmd)==MODE_SYNC || BUS_1553_CMD_WC(r->cmd)==MODE_SELF_TEST)
                    printf("MC%u TX %lu | SA=%u | CMD=0x%04X | STATUS=0x%04X | BCR=%u | DATA=0 | %s\n",
                           (unsigned)BUS_1553_CMD_WC(r->cmd),(unsigned long)r->tx,(unsigned)BUS_1553_CMD_SUB(r->cmd),(unsigned)r->cmd,
                           (unsigned)r->status,(r->status&STATUS_BCR_MASK)?1u:0u,r->status?"ENVIADO":"SILENCIO");
                else
                    printf("MC2 TX %lu | SA=%u | CMD=0x%04X | STATUS=0x%04X | BCR=%u | DATA=0 | ENVIADO\n",
                           (unsigned long)r->tx,(unsigned)BUS_1553_CMD_SUB(r->cmd),(unsigned)r->cmd,
                           (unsigned)r->status,(r->status&STATUS_BCR_MASK)?1u:0u);
            }
            signature_print();
            printf("Transacciones OK locales: %lu/%u\nFIN DEL INFORME RT\n",(unsigned long)(ok[0]+ok[1]+mc2_status_sent+mc18_status_sent+mc8_reset_ok+sync_apply_count+mc3_individual+mc3_broadcast+mc19_individual),EXPECTED_REPLIES+EXPECTED_BROADCAST+EXPECTED_MC2+EXPECTED_MC18+7u+8u+5u+12u);
        }
        tight_loop_contents();
    }
}