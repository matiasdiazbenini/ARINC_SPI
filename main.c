#include <stdio.h>
#include <stdint.h>
#include <stdbool.h>

#include "pico/stdlib.h"

#include "hardware/clocks.h"
#include "hardware/pio.h"
#include "hardware/regs/pio.h"
#include "hardware/gpio.h"

#include "bus/bus.h"
#include "bus/mil1553_rx.h"


/* ============================================================
 * CONFIGURACION
 * ============================================================
 */

#define TEST_TRANSACTIONS 540u
#define TEST_RT_ADDRESS 7u
#define BROADCAST_ADDRESS 31u
#define EXPECTED_REPLIES 272u
#define EXPECTED_FOREIGN 20u
#define EXPECTED_BROADCAST 12u
#define EXPECTED_MC2 60u
#define STATUS_BCR_MASK (1u << 4)
#define STATUS_TF_MASK (1u << 0)
#define MODE_INHIBIT_TF 6u
#define MODE_OVERRIDE_TF 7u
#define EXPECTED_MC6 8u
#define EXPECTED_MC7 9u
#define TF_FAULT_SA 28u
#define MODE_TRANSMIT_VECTOR 16u
#define EXPECTED_MC16 17u
#define SR_SET_SA 27u
#define SR_ACK_SA 26u
#define STATUS_SR_MASK (1u << 8)
#define MODE_TRANSMIT_STATUS 2u
#define MODE_RESET_RT 8u
#define EXPECTED_MC8 13u
#define MODE_SELF_TEST 3u
#define MODE_TRANSMIT_BIT 19u
#define EXPECTED_MC3 7u
#define EXPECTED_MC19 17u
#define MODE_SYNC 1u
#define MODE_SYNC_DATA 17u
#define EXPECTED_MC1 6u
#define EXPECTED_MC17 6u
#define SYNC_PROBE_SA 29u
#define SYNC_PROBE_WC 3u
#define EXPECTED_PROBES 14u

/* Tres ciclos del mismo bloque; los patrones DATA conservan su
 * contador de ocurrencias entre ciclos. bcr=-1 indica DATA normal.
 * last es la respuesta esperada para MC18 o el valor TX de MC17. */
#define TEST_CYCLES 3u
#define TEST_CYCLE_TRANSACTIONS 51u
#define MODE_TRANSMIT_LAST_COMMAND 18u
#define EXPECTED_MC18 93u
typedef struct { unsigned rt,tr,sa,field; int bcr; uint16_t last; uint16_t flags; } test_case_t;
static const test_case_t test_cases[TEST_CYCLE_TRANSACTIONS] = {
    {7u,0u,1u,1u,-1,0x0000u,0u}, /* 01 */
    {7u,1u,0u,18u,0,0x3821u,0u}, /* 02 */
    {7u,1u,1u,1u,-1,0x0000u,0u}, /* 03 */
    {7u,1u,31u,18u,0,0x3C21u,0u}, /* 04 */
    {20u,0u,5u,4u,-1,0x0000u,0u}, /* 05 */
    {20u,1u,5u,4u,-1,0x0000u,0u}, /* 06 */
    {7u,1u,31u,18u,0,0x3C21u,0u}, /* 07 */
    {7u,0u,15u,8u,-1,0x0000u,0u}, /* 08 */
    {7u,1u,0u,18u,0,0x39E8u,0u}, /* 09 */
    {7u,1u,15u,8u,-1,0x0000u,0u}, /* 10 */
    {7u,1u,31u,18u,0,0x3DE8u,0u}, /* 11 */
    {0u,0u,18u,16u,-1,0x0000u,0u}, /* 12 */
    {0u,1u,18u,16u,-1,0x0000u,0u}, /* 13 */
    {7u,1u,31u,18u,0,0x3DE8u,0u}, /* 14 */
    {7u,0u,30u,32u,-1,0x0000u,0u}, /* 15 */
    {7u,1u,0u,18u,0,0x3BC0u,0u}, /* 16 */
    {7u,1u,30u,32u,-1,0x0000u,0u}, /* 17 */
    {7u,1u,31u,18u,0,0x3FC0u,0u}, /* 18 */
    {30u,0u,30u,32u,-1,0x0000u,0u}, /* 19 */
    {30u,1u,30u,32u,-1,0x0000u,0u}, /* 20 */
    {7u,1u,31u,18u,0,0x3FC0u,0u}, /* 21 */
    {7u,1u,0u,2u,0,0x0000u,0u}, /* 22 */
    {31u,0u,1u,1u,-1,0x0000u,0u}, /* 23 */
    {7u,1u,0u,18u,1,0xF821u,0u}, /* 24 */
    {7u,1u,31u,18u,1,0xF821u,0u}, /* 25 */
    {7u,1u,0u,2u,1,0x0000u,0u}, /* 26 */
    {7u,1u,31u,18u,1,0x3C02u,0u}, /* 27 */
    {7u,1u,31u,2u,1,0x0000u,0u}, /* 28 */
    {7u,1u,1u,1u,-1,0x0000u,0u}, /* 29 */
    {7u,1u,0u,18u,0,0x3C21u,0u}, /* 30 */
    {7u,1u,31u,2u,0,0x0000u,0u}, /* 31 */
    {7u,1u,0u,2u,0,0x0000u,0u}, /* 32 */
    {31u,0u,15u,8u,-1,0x0000u,0u}, /* 33 */
    {7u,1u,0u,18u,1,0xF9E8u,0u}, /* 34 */
    {7u,1u,31u,18u,1,0xF9E8u,0u}, /* 35 */
    {7u,1u,0u,2u,1,0x0000u,0u}, /* 36 */
    {7u,1u,31u,18u,1,0x3C02u,0u}, /* 37 */
    {7u,1u,31u,2u,1,0x0000u,0u}, /* 38 */
    {7u,1u,15u,8u,-1,0x0000u,0u}, /* 39 */
    {7u,1u,0u,18u,0,0x3DE8u,0u}, /* 40 */
    {7u,1u,31u,2u,0,0x0000u,0u}, /* 41 */
    {7u,1u,0u,2u,0,0x0000u,0u}, /* 42 */
    {31u,0u,30u,32u,-1,0x0000u,0u}, /* 43 */
    {7u,1u,0u,18u,1,0xFBC0u,0u}, /* 44 */
    {7u,1u,31u,18u,1,0xFBC0u,0u}, /* 45 */
    {7u,1u,0u,2u,1,0x0000u,0u}, /* 46 */
    {7u,1u,31u,18u,1,0x3C02u,0u}, /* 47 */
    {7u,1u,31u,2u,1,0x0000u,0u}, /* 48 */
    {7u,1u,30u,32u,-1,0x0000u,0u}, /* 49 */
    {7u,1u,0u,18u,0,0x3FC0u,0u}, /* 50 */
    {7u,1u,31u,2u,0,0x0000u,0u}, /* 51 */
};
static const test_case_t reset_cases[36u] = {
    {31u,0u,1u,1u,-1,0x0000u,0u}, /* 154 */
    {7u,1u,0u,18u,1,0xF821u,0u}, /* 155 */
    {7u,1u,0u,8u,0,0x0000u,0u}, /* 156 */
    {7u,1u,31u,18u,0,0x3C08u,0u}, /* 157 */
    {7u,1u,0u,2u,0,0x0000u,0u}, /* 158 */
    {7u,1u,1u,1u,-1,0x0000u,0u}, /* 159 */
    {7u,1u,15u,8u,-1,0x0000u,0u}, /* 160 */
    {7u,1u,30u,32u,-1,0x0000u,0u}, /* 161 */
    {7u,1u,1u,1u,-1,0x0000u,0u}, /* 162 */
    {20u,1u,31u,8u,0,0x0000u,0u}, /* 163 */
    {7u,1u,0u,18u,0,0x3C21u,0u}, /* 164 */
    {7u,1u,1u,1u,-1,0x0000u,0u}, /* 165 */
    {31u,0u,15u,8u,-1,0x0000u,0u}, /* 166 */
    {7u,1u,31u,8u,0,0x0000u,0u}, /* 167 */
    {7u,1u,0u,18u,0,0x3FE8u,0u}, /* 168 */
    {7u,1u,1u,1u,-1,0x0000u,0u}, /* 169 */
    {7u,1u,15u,8u,-1,0x0000u,0u}, /* 170 */
    {7u,1u,30u,32u,-1,0x0000u,0u}, /* 171 */
    {31u,1u,0u,8u,0,0x0000u,0u}, /* 172 */
    {7u,1u,31u,18u,1,0xFC08u,0u}, /* 173 */
    {7u,1u,31u,2u,1,0x0000u,0u}, /* 174 */
    {7u,1u,1u,1u,-1,0x0000u,0u}, /* 175 */
    {7u,1u,15u,8u,-1,0x0000u,0u}, /* 176 */
    {7u,1u,30u,32u,-1,0x0000u,0u}, /* 177 */
    {7u,1u,1u,1u,-1,0x0000u,0u}, /* 178 */
    {31u,1u,31u,8u,0,0x0000u,0u}, /* 179 */
    {7u,1u,0u,18u,1,0xFFE8u,0u}, /* 180 */
    {7u,1u,0u,2u,1,0x0000u,0u}, /* 181 */
    {7u,1u,1u,1u,-1,0x0000u,0u}, /* 182 */
    {7u,1u,15u,8u,-1,0x0000u,0u}, /* 183 */
    {7u,1u,30u,32u,-1,0x0000u,0u}, /* 184 */
    {0u,1u,0u,8u,0,0x0000u,0u}, /* 185 */
    {7u,1u,31u,18u,0,0x3FC0u,0u}, /* 186 */
    {7u,1u,30u,32u,-1,0x0000u,0u}, /* 187 */
    {7u,1u,31u,2u,0,0x0000u,0u}, /* 188 */
    {7u,0u,1u,1u,-1,0x0000u,0u}, /* 189 */
};
static const test_case_t sync_cases[42u] = {
    {7u,1u,29u,3u,-1,0x0000u,0u}, /* 190 */
    {7u,1u,0u,1u,0,0x0000u,0u}, /* 191 */
    {7u,1u,0u,18u,0,0x3C01u,0u}, /* 192 */
    {7u,1u,29u,3u,-1,0x0000u,0u}, /* 193 */
    {7u,0u,0u,17u,0,0xFFFFu,0u}, /* 194 */
    {7u,1u,31u,18u,0,0x3811u,0u}, /* 195 */
    {7u,1u,29u,3u,-1,0x0000u,0u}, /* 196 */
    {20u,0u,31u,17u,0,0xDEADu,0u}, /* 197 */
    {7u,1u,0u,18u,0,0x3FA3u,0u}, /* 198 */
    {7u,1u,29u,3u,-1,0x0000u,0u}, /* 199 */
    {20u,1u,0u,1u,0,0x0000u,0u}, /* 200 */
    {7u,1u,31u,18u,0,0x3FA3u,0u}, /* 201 */
    {7u,1u,29u,3u,-1,0x0000u,0u}, /* 202 */
    {31u,0u,31u,17u,0,0xA55Au,0u}, /* 203 */
    {7u,1u,0u,18u,1,0xFBF1u,0u}, /* 204 */
    {7u,1u,31u,2u,1,0x0000u,0u}, /* 205 */
    {7u,1u,29u,3u,-1,0x0000u,0u}, /* 206 */
    {31u,1u,31u,1u,0,0x0000u,0u}, /* 207 */
    {7u,1u,31u,18u,1,0xFFE1u,0u}, /* 208 */
    {7u,1u,29u,3u,-1,0x0000u,0u}, /* 209 */
    {7u,0u,31u,17u,0,0x1234u,0u}, /* 210 */
    {7u,1u,0u,18u,0,0x3BF1u,0u}, /* 211 */
    {7u,1u,29u,3u,-1,0x0000u,0u}, /* 212 */
    {7u,1u,31u,1u,0,0x0000u,0u}, /* 213 */
    {7u,1u,31u,18u,0,0x3FE1u,0u}, /* 214 */
    {7u,1u,29u,3u,-1,0x0000u,0u}, /* 215 */
    {31u,0u,0u,17u,0,0x0000u,0u}, /* 216 */
    {7u,1u,31u,18u,1,0xF811u,0u}, /* 217 */
    {7u,1u,29u,3u,-1,0x0000u,0u}, /* 218 */
    {31u,1u,0u,1u,0,0x0000u,0u}, /* 219 */
    {7u,1u,0u,18u,1,0xFC01u,0u}, /* 220 */
    {7u,1u,29u,3u,-1,0x0000u,0u}, /* 221 */
    {0u,0u,0u,17u,0,0xBEEFu,0u}, /* 222 */
    {7u,1u,29u,3u,-1,0x0000u,0u}, /* 223 */
    {0u,1u,31u,1u,0,0x0000u,0u}, /* 224 */
    {7u,1u,29u,3u,-1,0x0000u,0u}, /* 225 */
    {7u,1u,0u,8u,0,0x0000u,0u}, /* 226 */
    {7u,1u,0u,18u,0,0x3C08u,0u}, /* 227 */
    {7u,1u,29u,3u,-1,0x0000u,0u}, /* 228 */
    {7u,1u,1u,1u,-1,0x0000u,0u}, /* 229 */
    {7u,0u,1u,1u,-1,0x0000u,0u}, /* 230 */
    {7u,1u,0u,2u,0,0x0000u,0u}, /* 231 */
};
static const test_case_t bit_cases[33u] = {
    {7u,1u,0u,19u,0,0x0000u,0u}, /* 232 */
    {7u,1u,31u,18u,0,0x3C13u,0u}, /* 233 */
    {7u,1u,0u,3u,0,0x0000u,0u}, /* 234 */
    {7u,1u,0u,18u,0,0x3C03u,0u}, /* 235 */
    {7u,1u,31u,19u,0,0x8001u,0u}, /* 236 */
    {7u,1u,0u,2u,0,0x0000u,0u}, /* 237 */
    {7u,1u,31u,18u,0,0x3C02u,0u}, /* 238 */
    {7u,1u,0u,19u,0,0x8001u,0u}, /* 239 */
    {20u,1u,31u,3u,0,0x0000u,0u}, /* 240 */
    {7u,1u,31u,19u,0,0x8001u,0u}, /* 241 */
    {31u,1u,0u,3u,0,0x0000u,0u}, /* 242 */
    {7u,1u,31u,2u,1,0x0000u,0u}, /* 243 */
    {7u,1u,0u,18u,1,0x3FE2u,0u}, /* 244 */
    {7u,1u,0u,19u,0,0x8002u,0u}, /* 245 */
    {7u,1u,0u,2u,0,0x0000u,0u}, /* 246 */
    {20u,1u,0u,19u,0,0x0000u,0u}, /* 247 */
    {7u,1u,31u,19u,0,0x8002u,0u}, /* 248 */
    {7u,1u,31u,3u,0,0x0000u,0u}, /* 249 */
    {7u,1u,0u,19u,0,0x8003u,0u}, /* 250 */
    {31u,1u,31u,3u,0,0x0000u,0u}, /* 251 */
    {7u,1u,31u,18u,1,0xFFE3u,0u}, /* 252 */
    {7u,1u,31u,19u,0,0x8004u,0u}, /* 253 */
    {0u,1u,0u,3u,0,0x0000u,0u}, /* 254 */
    {0u,1u,31u,19u,0,0x0000u,0u}, /* 255 */
    {7u,1u,0u,19u,0,0x8004u,0u}, /* 256 */
    {7u,1u,31u,8u,0,0x0000u,0u}, /* 257 */
    {7u,1u,31u,19u,0,0x0000u,0u}, /* 258 */
    {7u,1u,0u,3u,0,0x0000u,0u}, /* 259 */
    {7u,1u,0u,19u,0,0x8001u,0u}, /* 260 */
    {31u,1u,0u,8u,0,0x0000u,0u}, /* 261 */
    {7u,1u,0u,2u,1,0x0000u,0u}, /* 262 */
    {7u,1u,31u,19u,0,0x0000u,0u}, /* 263 */
    {7u,1u,31u,2u,0,0x0000u,0u}, /* 264 */
};
static const test_case_t tf_cases[40u] = {
    {7u,1u,0u,7u,0,0x0000u,0u}, /* 265 */
    {7u,0u,28u,1u,-1,0xA55Au,1u}, /* 266 */
    {7u,1u,0u,2u,0,0x0000u,1u}, /* 267 */
    {7u,1u,31u,6u,0,0x0000u,0u}, /* 268 */
    {7u,1u,0u,18u,0,0x3FE6u,0u}, /* 269 */
    {7u,1u,31u,19u,0,0x0000u,0u}, /* 270 */
    {7u,1u,1u,1u,-1,0x0000u,0u}, /* 271 */
    {20u,1u,0u,7u,0,0x0000u,0u}, /* 272 */
    {7u,1u,31u,2u,0,0x0000u,0u}, /* 273 */
    {7u,1u,0u,7u,0,0x0000u,1u}, /* 274 */
    {7u,1u,1u,1u,-1,0x0000u,1u}, /* 275 */
    {20u,1u,31u,6u,0,0x0000u,0u}, /* 276 */
    {20u,0u,28u,1u,-1,0x5AA5u,0u}, /* 277 */
    {7u,1u,0u,18u,0,0x3C21u,1u}, /* 278 */
    {31u,1u,0u,6u,0,0x0000u,0u}, /* 279 */
    {7u,1u,0u,2u,1,0x0000u,0u}, /* 280 */
    {7u,1u,31u,18u,1,0x3C02u,0u}, /* 281 */
    {31u,1u,31u,7u,0,0x0000u,0u}, /* 282 */
    {7u,1u,31u,18u,1,0xFFE7u,1u}, /* 283 */
    {7u,1u,0u,19u,0,0x0000u,1u}, /* 284 */
    {7u,1u,31u,6u,0,0x0000u,0u}, /* 285 */
    {7u,0u,28u,1u,-1,0x5AA5u,0u}, /* 286 */
    {7u,1u,31u,7u,0,0x0000u,0u}, /* 287 */
    {7u,1u,31u,2u,0,0x0000u,0u}, /* 288 */
    {31u,1u,31u,6u,0,0x0000u,0u}, /* 289 */
    {7u,0u,28u,1u,-1,0xA55Au,0u}, /* 290 */
    {31u,1u,0u,7u,0,0x0000u,0u}, /* 291 */
    {7u,1u,0u,2u,1,0x0000u,1u}, /* 292 */
    {7u,1u,0u,6u,0,0x0000u,0u}, /* 293 */
    {7u,1u,0u,8u,0,0x0000u,0u}, /* 294 */
    {7u,0u,28u,1u,-1,0xA55Au,1u}, /* 295 */
    {0u,1u,31u,7u,0,0x0000u,0u}, /* 296 */
    {7u,1u,31u,2u,0,0x0000u,1u}, /* 297 */
    {31u,1u,31u,8u,0,0x0000u,0u}, /* 298 */
    {7u,1u,0u,2u,1,0x0000u,0u}, /* 299 */
    {7u,1u,31u,6u,0,0x0000u,0u}, /* 300 */
    {7u,1u,31u,7u,0,0x0000u,0u}, /* 301 */
    {7u,0u,28u,1u,-1,0x5AA5u,0u}, /* 302 */
    {7u,1u,31u,18u,0,0x3B81u,0u}, /* 303 */
    {7u,1u,0u,2u,0,0x0000u,0u}, /* 304 */
};
static const test_case_t vector_cases[44u] = {
    {7u,1u,0u,16u,0,0x0000u,0x0000u}, /* 305 */
    {7u,0u,27u,1u,-1,0x0001u,0x0100u}, /* 306 */
    {7u,1u,0u,2u,0,0x0000u,0x0100u}, /* 307 */
    {7u,1u,31u,16u,0,0x0001u,0x0100u}, /* 308 */
    {7u,0u,27u,1u,-1,0x0004u,0x0100u}, /* 309 */
    {7u,1u,0u,18u,0,0x3B61u,0x0100u}, /* 310 */
    {7u,1u,0u,16u,0,0x0005u,0x0100u}, /* 311 */
    {7u,1u,31u,16u,0,0x0005u,0x0100u}, /* 312 */
    {20u,1u,0u,16u,0,0x0000u,0x0000u}, /* 313 */
    {7u,1u,31u,2u,0,0x0000u,0x0100u}, /* 314 */
    {7u,0u,26u,1u,-1,0x0001u,0x0100u}, /* 315 */
    {7u,1u,0u,16u,0,0x0004u,0x0100u}, /* 316 */
    {20u,0u,26u,1u,-1,0x0004u,0x0000u}, /* 317 */
    {7u,1u,31u,16u,0,0x0004u,0x0100u}, /* 318 */
    {7u,0u,26u,1u,-1,0x0002u,0x0100u}, /* 319 */
    {7u,1u,0u,16u,0,0x0004u,0x0100u}, /* 320 */
    {7u,0u,28u,1u,-1,0xA55Au,0x0101u}, /* 321 */
    {7u,1u,31u,6u,0,0x0000u,0x0100u}, /* 322 */
    {7u,1u,31u,16u,0,0x0004u,0x0100u}, /* 323 */
    {7u,1u,0u,7u,0,0x0000u,0x0101u}, /* 324 */
    {7u,1u,0u,16u,0,0x0004u,0x0101u}, /* 325 */
    {7u,0u,28u,1u,-1,0x5AA5u,0x0100u}, /* 326 */
    {7u,0u,26u,1u,-1,0x0004u,0x0000u}, /* 327 */
    {7u,1u,31u,16u,0,0x0000u,0x0000u}, /* 328 */
    {7u,0u,27u,1u,-1,0x0003u,0x0100u}, /* 329 */
    {31u,0u,1u,1u,-1,0x0000u,0x0000u}, /* 330 */
    {7u,1u,0u,2u,1,0x0000u,0x0100u}, /* 331 */
    {7u,1u,0u,16u,0,0x0003u,0x0100u}, /* 332 */
    {7u,1u,31u,18u,0,0x3C10u,0x0100u}, /* 333 */
    {7u,1u,31u,8u,0,0x0000u,0x0100u}, /* 334 */
    {7u,1u,31u,16u,0,0x0000u,0x0000u}, /* 335 */
    {7u,0u,27u,1u,-1,0x0002u,0x0100u}, /* 336 */
    {7u,1u,1u,1u,-1,0x0000u,0x0100u}, /* 337 */
    {7u,1u,0u,19u,0,0x0000u,0x0100u}, /* 338 */
    {0u,1u,31u,16u,0,0x0000u,0x0000u}, /* 339 */
    {7u,1u,0u,16u,0,0x0002u,0x0100u}, /* 340 */
    {31u,1u,0u,8u,0,0x0000u,0x0000u}, /* 341 */
    {7u,1u,31u,2u,1,0x0000u,0x0000u}, /* 342 */
    {7u,1u,31u,16u,0,0x0000u,0x0000u}, /* 343 */
    {7u,0u,27u,1u,-1,0x0001u,0x0100u}, /* 344 */
    {7u,0u,27u,1u,-1,0x0001u,0x0100u}, /* 345 */
    {7u,0u,26u,1u,-1,0x0001u,0x0000u}, /* 346 */
    {7u,1u,0u,16u,0,0x0000u,0x0000u}, /* 347 */
    {7u,1u,0u,2u,0,0x0000u,0x0000u}, /* 348 */
};
/* Sufijo de diagnostico: precursor TX229 seguido de TX230 o un patron alternativo. */
static const test_case_t diag_cases[192u] = {
    {7u,1u,1u,1u,-1,0x65F9u,0u}, /* 349 */
    {7u,0u,1u,1u,-1,0xFCF8u,0u}, /* 350 */
    {7u,1u,1u,1u,-1,0x65F9u,0u}, /* 351 */
    {7u,0u,1u,1u,-1,0xFCF9u,0u}, /* 352 */
    {7u,1u,1u,1u,-1,0x65F9u,0u}, /* 353 */
    {7u,0u,1u,1u,-1,0x0000u,0u}, /* 354 */
    {7u,1u,1u,1u,-1,0x65F9u,0u}, /* 355 */
    {7u,0u,1u,1u,-1,0x0001u,0u}, /* 356 */
    {7u,1u,1u,1u,-1,0x65F9u,0u}, /* 357 */
    {7u,0u,1u,1u,-1,0xFCF8u,0u}, /* 358 */
    {7u,1u,1u,1u,-1,0x65F9u,0u}, /* 359 */
    {7u,0u,1u,1u,-1,0xFCF9u,0u}, /* 360 */
    {7u,1u,1u,1u,-1,0x65F9u,0u}, /* 361 */
    {7u,0u,1u,1u,-1,0x0000u,0u}, /* 362 */
    {7u,1u,1u,1u,-1,0x65F9u,0u}, /* 363 */
    {7u,0u,1u,1u,-1,0x0001u,0u}, /* 364 */
    {7u,1u,1u,1u,-1,0x65F9u,0u}, /* 365 */
    {7u,0u,1u,1u,-1,0xFCF8u,0u}, /* 366 */
    {7u,1u,1u,1u,-1,0x65F9u,0u}, /* 367 */
    {7u,0u,1u,1u,-1,0xFCF9u,0u}, /* 368 */
    {7u,1u,1u,1u,-1,0x65F9u,0u}, /* 369 */
    {7u,0u,1u,1u,-1,0x0000u,0u}, /* 370 */
    {7u,1u,1u,1u,-1,0x65F9u,0u}, /* 371 */
    {7u,0u,1u,1u,-1,0x0001u,0u}, /* 372 */
    {7u,1u,1u,1u,-1,0x65F9u,0u}, /* 373 */
    {7u,0u,1u,1u,-1,0xFCF8u,0u}, /* 374 */
    {7u,1u,1u,1u,-1,0x65F9u,0u}, /* 375 */
    {7u,0u,1u,1u,-1,0xFCF9u,0u}, /* 376 */
    {7u,1u,1u,1u,-1,0x65F9u,0u}, /* 377 */
    {7u,0u,1u,1u,-1,0x0000u,0u}, /* 378 */
    {7u,1u,1u,1u,-1,0x65F9u,0u}, /* 379 */
    {7u,0u,1u,1u,-1,0x0001u,0u}, /* 380 */
    {7u,1u,1u,1u,-1,0x65F9u,0u}, /* 381 */
    {7u,0u,1u,1u,-1,0xFCF8u,0u}, /* 382 */
    {7u,1u,1u,1u,-1,0x65F9u,0u}, /* 383 */
    {7u,0u,1u,1u,-1,0xFCF9u,0u}, /* 384 */
    {7u,1u,1u,1u,-1,0x65F9u,0u}, /* 385 */
    {7u,0u,1u,1u,-1,0x0000u,0u}, /* 386 */
    {7u,1u,1u,1u,-1,0x65F9u,0u}, /* 387 */
    {7u,0u,1u,1u,-1,0x0001u,0u}, /* 388 */
    {7u,1u,1u,1u,-1,0x65F9u,0u}, /* 389 */
    {7u,0u,1u,1u,-1,0xFCF8u,0u}, /* 390 */
    {7u,1u,1u,1u,-1,0x65F9u,0u}, /* 391 */
    {7u,0u,1u,1u,-1,0xFCF9u,0u}, /* 392 */
    {7u,1u,1u,1u,-1,0x65F9u,0u}, /* 393 */
    {7u,0u,1u,1u,-1,0x0000u,0u}, /* 394 */
    {7u,1u,1u,1u,-1,0x65F9u,0u}, /* 395 */
    {7u,0u,1u,1u,-1,0x0001u,0u}, /* 396 */
    {7u,1u,1u,1u,-1,0x65F9u,0u}, /* 397 */
    {7u,0u,1u,1u,-1,0xFCF8u,0u}, /* 398 */
    {7u,1u,1u,1u,-1,0x65F9u,0u}, /* 399 */
    {7u,0u,1u,1u,-1,0xFCF9u,0u}, /* 400 */
    {7u,1u,1u,1u,-1,0x65F9u,0u}, /* 401 */
    {7u,0u,1u,1u,-1,0x0000u,0u}, /* 402 */
    {7u,1u,1u,1u,-1,0x65F9u,0u}, /* 403 */
    {7u,0u,1u,1u,-1,0x0001u,0u}, /* 404 */
    {7u,1u,1u,1u,-1,0x65F9u,0u}, /* 405 */
    {7u,0u,1u,1u,-1,0xFCF8u,0u}, /* 406 */
    {7u,1u,1u,1u,-1,0x65F9u,0u}, /* 407 */
    {7u,0u,1u,1u,-1,0xFCF9u,0u}, /* 408 */
    {7u,1u,1u,1u,-1,0x65F9u,0u}, /* 409 */
    {7u,0u,1u,1u,-1,0x0000u,0u}, /* 410 */
    {7u,1u,1u,1u,-1,0x65F9u,0u}, /* 411 */
    {7u,0u,1u,1u,-1,0x0001u,0u}, /* 412 */
    {7u,1u,1u,1u,-1,0x65F9u,0u}, /* 413 */
    {7u,0u,1u,1u,-1,0xFCF8u,0u}, /* 414 */
    {7u,1u,1u,1u,-1,0x65F9u,0u}, /* 415 */
    {7u,0u,1u,1u,-1,0xFCF9u,0u}, /* 416 */
    {7u,1u,1u,1u,-1,0x65F9u,0u}, /* 417 */
    {7u,0u,1u,1u,-1,0x0000u,0u}, /* 418 */
    {7u,1u,1u,1u,-1,0x65F9u,0u}, /* 419 */
    {7u,0u,1u,1u,-1,0x0001u,0u}, /* 420 */
    {7u,1u,1u,1u,-1,0x65F9u,0u}, /* 421 */
    {7u,0u,1u,1u,-1,0xFCF8u,0u}, /* 422 */
    {7u,1u,1u,1u,-1,0x65F9u,0u}, /* 423 */
    {7u,0u,1u,1u,-1,0xFCF9u,0u}, /* 424 */
    {7u,1u,1u,1u,-1,0x65F9u,0u}, /* 425 */
    {7u,0u,1u,1u,-1,0x0000u,0u}, /* 426 */
    {7u,1u,1u,1u,-1,0x65F9u,0u}, /* 427 */
    {7u,0u,1u,1u,-1,0x0001u,0u}, /* 428 */
    {7u,1u,1u,1u,-1,0x65F9u,0u}, /* 429 */
    {7u,0u,1u,1u,-1,0xFCF8u,0u}, /* 430 */
    {7u,1u,1u,1u,-1,0x65F9u,0u}, /* 431 */
    {7u,0u,1u,1u,-1,0xFCF9u,0u}, /* 432 */
    {7u,1u,1u,1u,-1,0x65F9u,0u}, /* 433 */
    {7u,0u,1u,1u,-1,0x0000u,0u}, /* 434 */
    {7u,1u,1u,1u,-1,0x65F9u,0u}, /* 435 */
    {7u,0u,1u,1u,-1,0x0001u,0u}, /* 436 */
    {7u,1u,1u,1u,-1,0x65F9u,0u}, /* 437 */
    {7u,0u,1u,1u,-1,0xFCF8u,0u}, /* 438 */
    {7u,1u,1u,1u,-1,0x65F9u,0u}, /* 439 */
    {7u,0u,1u,1u,-1,0xFCF9u,0u}, /* 440 */
    {7u,1u,1u,1u,-1,0x65F9u,0u}, /* 441 */
    {7u,0u,1u,1u,-1,0x0000u,0u}, /* 442 */
    {7u,1u,1u,1u,-1,0x65F9u,0u}, /* 443 */
    {7u,0u,1u,1u,-1,0x0001u,0u}, /* 444 */
    {7u,1u,1u,1u,-1,0x65F9u,0u}, /* 445 */
    {7u,0u,1u,1u,-1,0xFCF8u,0u}, /* 446 */
    {7u,1u,1u,1u,-1,0x65F9u,0u}, /* 447 */
    {7u,0u,1u,1u,-1,0xFCF9u,0u}, /* 448 */
    {7u,1u,1u,1u,-1,0x65F9u,0u}, /* 449 */
    {7u,0u,1u,1u,-1,0x0000u,0u}, /* 450 */
    {7u,1u,1u,1u,-1,0x65F9u,0u}, /* 451 */
    {7u,0u,1u,1u,-1,0x0001u,0u}, /* 452 */
    {7u,1u,1u,1u,-1,0x65F9u,0u}, /* 453 */
    {7u,0u,1u,1u,-1,0xFCF8u,0u}, /* 454 */
    {7u,1u,1u,1u,-1,0x65F9u,0u}, /* 455 */
    {7u,0u,1u,1u,-1,0xFCF9u,0u}, /* 456 */
    {7u,1u,1u,1u,-1,0x65F9u,0u}, /* 457 */
    {7u,0u,1u,1u,-1,0x0000u,0u}, /* 458 */
    {7u,1u,1u,1u,-1,0x65F9u,0u}, /* 459 */
    {7u,0u,1u,1u,-1,0x0001u,0u}, /* 460 */
    {7u,1u,1u,1u,-1,0x65F9u,0u}, /* 461 */
    {7u,0u,1u,1u,-1,0xFCF8u,0u}, /* 462 */
    {7u,1u,1u,1u,-1,0x65F9u,0u}, /* 463 */
    {7u,0u,1u,1u,-1,0xFCF9u,0u}, /* 464 */
    {7u,1u,1u,1u,-1,0x65F9u,0u}, /* 465 */
    {7u,0u,1u,1u,-1,0x0000u,0u}, /* 466 */
    {7u,1u,1u,1u,-1,0x65F9u,0u}, /* 467 */
    {7u,0u,1u,1u,-1,0x0001u,0u}, /* 468 */
    {7u,1u,1u,1u,-1,0x65F9u,0u}, /* 469 */
    {7u,0u,1u,1u,-1,0xFCF8u,0u}, /* 470 */
    {7u,1u,1u,1u,-1,0x65F9u,0u}, /* 471 */
    {7u,0u,1u,1u,-1,0xFCF9u,0u}, /* 472 */
    {7u,1u,1u,1u,-1,0x65F9u,0u}, /* 473 */
    {7u,0u,1u,1u,-1,0x0000u,0u}, /* 474 */
    {7u,1u,1u,1u,-1,0x65F9u,0u}, /* 475 */
    {7u,0u,1u,1u,-1,0x0001u,0u}, /* 476 */
    {7u,1u,1u,1u,-1,0x65F9u,0u}, /* 477 */
    {7u,0u,1u,1u,-1,0xFCF8u,0u}, /* 478 */
    {7u,1u,1u,1u,-1,0x65F9u,0u}, /* 479 */
    {7u,0u,1u,1u,-1,0xFCF9u,0u}, /* 480 */
    {7u,1u,1u,1u,-1,0x65F9u,0u}, /* 481 */
    {7u,0u,1u,1u,-1,0x0000u,0u}, /* 482 */
    {7u,1u,1u,1u,-1,0x65F9u,0u}, /* 483 */
    {7u,0u,1u,1u,-1,0x0001u,0u}, /* 484 */
    {7u,1u,1u,1u,-1,0x65F9u,0u}, /* 485 */
    {7u,0u,1u,1u,-1,0xFCF8u,0u}, /* 486 */
    {7u,1u,1u,1u,-1,0x65F9u,0u}, /* 487 */
    {7u,0u,1u,1u,-1,0xFCF9u,0u}, /* 488 */
    {7u,1u,1u,1u,-1,0x65F9u,0u}, /* 489 */
    {7u,0u,1u,1u,-1,0x0000u,0u}, /* 490 */
    {7u,1u,1u,1u,-1,0x65F9u,0u}, /* 491 */
    {7u,0u,1u,1u,-1,0x0001u,0u}, /* 492 */
    {7u,1u,1u,1u,-1,0x65F9u,0u}, /* 493 */
    {7u,0u,1u,1u,-1,0xFCF8u,0u}, /* 494 */
    {7u,1u,1u,1u,-1,0x65F9u,0u}, /* 495 */
    {7u,0u,1u,1u,-1,0xFCF9u,0u}, /* 496 */
    {7u,1u,1u,1u,-1,0x65F9u,0u}, /* 497 */
    {7u,0u,1u,1u,-1,0x0000u,0u}, /* 498 */
    {7u,1u,1u,1u,-1,0x65F9u,0u}, /* 499 */
    {7u,0u,1u,1u,-1,0x0001u,0u}, /* 500 */
    {7u,1u,1u,1u,-1,0x65F9u,0u}, /* 501 */
    {7u,0u,1u,1u,-1,0xFCF8u,0u}, /* 502 */
    {7u,1u,1u,1u,-1,0x65F9u,0u}, /* 503 */
    {7u,0u,1u,1u,-1,0xFCF9u,0u}, /* 504 */
    {7u,1u,1u,1u,-1,0x65F9u,0u}, /* 505 */
    {7u,0u,1u,1u,-1,0x0000u,0u}, /* 506 */
    {7u,1u,1u,1u,-1,0x65F9u,0u}, /* 507 */
    {7u,0u,1u,1u,-1,0x0001u,0u}, /* 508 */
    {7u,1u,1u,1u,-1,0x65F9u,0u}, /* 509 */
    {7u,0u,1u,1u,-1,0xFCF8u,0u}, /* 510 */
    {7u,1u,1u,1u,-1,0x65F9u,0u}, /* 511 */
    {7u,0u,1u,1u,-1,0xFCF9u,0u}, /* 512 */
    {7u,1u,1u,1u,-1,0x65F9u,0u}, /* 513 */
    {7u,0u,1u,1u,-1,0x0000u,0u}, /* 514 */
    {7u,1u,1u,1u,-1,0x65F9u,0u}, /* 515 */
    {7u,0u,1u,1u,-1,0x0001u,0u}, /* 516 */
    {7u,1u,1u,1u,-1,0x65F9u,0u}, /* 517 */
    {7u,0u,1u,1u,-1,0xFCF8u,0u}, /* 518 */
    {7u,1u,1u,1u,-1,0x65F9u,0u}, /* 519 */
    {7u,0u,1u,1u,-1,0xFCF9u,0u}, /* 520 */
    {7u,1u,1u,1u,-1,0x65F9u,0u}, /* 521 */
    {7u,0u,1u,1u,-1,0x0000u,0u}, /* 522 */
    {7u,1u,1u,1u,-1,0x65F9u,0u}, /* 523 */
    {7u,0u,1u,1u,-1,0x0001u,0u}, /* 524 */
    {7u,1u,1u,1u,-1,0x65F9u,0u}, /* 525 */
    {7u,0u,1u,1u,-1,0xFCF8u,0u}, /* 526 */
    {7u,1u,1u,1u,-1,0x65F9u,0u}, /* 527 */
    {7u,0u,1u,1u,-1,0xFCF9u,0u}, /* 528 */
    {7u,1u,1u,1u,-1,0x65F9u,0u}, /* 529 */
    {7u,0u,1u,1u,-1,0x0000u,0u}, /* 530 */
    {7u,1u,1u,1u,-1,0x65F9u,0u}, /* 531 */
    {7u,0u,1u,1u,-1,0x0001u,0u}, /* 532 */
    {7u,1u,1u,1u,-1,0x65F9u,0u}, /* 533 */
    {7u,0u,1u,1u,-1,0xFCF8u,0u}, /* 534 */
    {7u,1u,1u,1u,-1,0x65F9u,0u}, /* 535 */
    {7u,0u,1u,1u,-1,0xFCF9u,0u}, /* 536 */
    {7u,1u,1u,1u,-1,0x65F9u,0u}, /* 537 */
    {7u,0u,1u,1u,-1,0x0000u,0u}, /* 538 */
    {7u,1u,1u,1u,-1,0x65F9u,0u}, /* 539 */
    {7u,0u,1u,1u,-1,0x0001u,0u}, /* 540 */
};
_Static_assert(TEST_TRANSACTIONS == TEST_CYCLES * TEST_CYCLE_TRANSACTIONS + 36u + 42u + 33u + 40u + 44u + 192u, "schedule");
static const test_case_t *scheduled_case(unsigned index)
{
    if(index>348u)return &diag_cases[index-349u];
    if(index>304u)return &vector_cases[index-305u];
    if(index>264u)return &tf_cases[index-265u];
    if(index>231u)return &bit_cases[index-232u];
    if(index>189u)return &sync_cases[index-190u];
    if(index>TEST_CYCLES*TEST_CYCLE_TRANSACTIONS)
        return &reset_cases[index-1u-TEST_CYCLES*TEST_CYCLE_TRANSACTIONS];
    return &test_cases[(index-1u)%TEST_CYCLE_TRANSACTIONS];
}
static uint16_t scheduled_command(unsigned index)
{
    const test_case_t *c=scheduled_case(index);
    return BUS_1553_CMD_MAKE(c->rt,c->tr,c->sa,c->field);
}

/* Estado esperado de las lecturas de aplicacion, 3 palabras: REF, GEN, MC. */
static bool sync_probe_expected(unsigned tx, uint16_t out[3])
{
    switch(tx){
    case 190u: out[0]=0x0000u;out[1]=0u;out[2]=0u;return true;
    case 193u: out[0]=0x0000u;out[1]=1u;out[2]=1u;return true;
    case 196u: out[0]=0xFFFFu;out[1]=2u;out[2]=17u;return true;
    case 199u: out[0]=0xFFFFu;out[1]=2u;out[2]=17u;return true;
    case 202u: out[0]=0xFFFFu;out[1]=2u;out[2]=17u;return true;
    case 206u: out[0]=0xA55Au;out[1]=3u;out[2]=17u;return true;
    case 209u: out[0]=0x0000u;out[1]=4u;out[2]=1u;return true;
    case 212u: out[0]=0x1234u;out[1]=5u;out[2]=17u;return true;
    case 215u: out[0]=0x0000u;out[1]=6u;out[2]=1u;return true;
    case 218u: out[0]=0x0000u;out[1]=7u;out[2]=17u;return true;
    case 221u: out[0]=0x0000u;out[1]=8u;out[2]=1u;return true;
    case 223u: out[0]=0x0000u;out[1]=8u;out[2]=1u;return true;
    case 225u: out[0]=0x0000u;out[1]=8u;out[2]=1u;return true;
    case 228u: out[0]=0x0000u;out[1]=0u;out[2]=0u;return true;
    default: return false;
    }
}



#define BM_WORD_TIMEOUT_US          1000ull
#define TEST_END_SILENCE_US         1500000ull
#define PRINT_FIRST_TRANSACTIONS    TEST_TRANSACTIONS
#define BM_MAX_DATA_WORDS           32u
#define EDGE_MONITOR_WINDOW_US      200ull
#define SM0_WARMUP_COUNT            5u
#define BM_DIAG_MAX_SAVED           540u
_Static_assert(BM_DIAG_MAX_SAVED >= TEST_TRANSACTIONS, "BM requires a saved detail per transaction");


/* ============================================================
 * PIO / GPIO
 * ============================================================
 */

#define BM_RX_PIO                   pio1
#define BM_RX_SM_CMD                0u
#define BM_RX_SM_DATA_BC_TO_RT      1u
#define BM_RX_SM_DATA_RT_TO_BC      2u


/* ============================================================
 * ESTADOS
 * ============================================================
 */

typedef enum
{
    BM_WAIT_COMMAND = 0,

    BM_BC_TO_RT_DATA,
    BM_BC_TO_RT_STATUS,

    BM_RT_TO_BC_STATUS,
    BM_RT_TO_BC_DATA,
    BM_MODE_GUARD

} bm_state_t;


/* ============================================================
 * TRANSACCION
 * ============================================================
 */

typedef struct
{
    uint32_t index;

    uint16_t command;
    bool command_parity_ok;

    uint8_t rt_address;
    uint8_t tr;
    uint8_t subaddress;
    uint8_t word_count;
    bool mode_status;

    uint16_t data[BM_MAX_DATA_WORDS];
    bool data_parity_ok[BM_MAX_DATA_WORDS];

    uint8_t data_count;

    uint16_t status;

    bool status_seen;
    bool status_parity_ok;

    uint8_t status_rt;

    bool status_message_error;
    bool sequence_ok;
    bool valid;

} mil1553_transaction_t;


/* ============================================================
 * ESTADISTICAS
 * ============================================================
 */

typedef struct
{
    uint32_t transactions_started;
    uint32_t transactions_completed;
    uint32_t transactions_valid;
    uint32_t transactions_invalid;

    uint32_t bc_to_rt_started;
    uint32_t bc_to_rt_valid;

    uint32_t rt_to_bc_started;
    uint32_t rt_to_bc_valid;

    uint32_t command_parity_errors;
    uint32_t data_parity_errors;
    uint32_t status_parity_errors;

    uint32_t status_rt_mismatch;
    uint32_t status_message_error;

    uint32_t data_words_received;

    uint32_t sequence_errors;
    uint32_t timeout_errors;
    uint32_t unsupported_mode_codes;

} bm_stats_t;


/* ============================================================
 * DIAGNOSTICO FISICO BUS_PIN_P
 * ============================================================
 */

typedef struct
{
    uint32_t edges;

    uint8_t initial_level;
    uint8_t final_level;

    uint8_t pc_before_rearm;
    uint8_t pc_after_rearm;
    uint8_t pc_after_window;

    uint8_t fifo_after_window;

} edge_diag_t;


/* ============================================================
 * DIAGNOSTICO DATA
 * ============================================================
 *
 * SM1 = BC -> RT
 * SM2 = RT -> BC
 *
 * El diagnostico no modifica el programa PIO.
 * ============================================================
 */

typedef struct
{
    uint64_t phase_start_us;
    uint64_t last_poll_us;
    uint64_t last_read_us;

    uint32_t max_poll_gap_us;
    uint32_t max_read_gap_us;
    uint32_t first_read_us;

    uint8_t max_fifo;

    uint8_t sm;
    uint8_t reads;
    uint8_t max_read_gap_at;

    uint8_t pc_end_data;
    uint8_t fifo_end_data;

    uint8_t pc_timeout;
    uint8_t fifo_timeout;

    bm_state_t timeout_state;

    bool phase_started;
    bool data_snapshot;

    bool rxstall;
    bool timeout;
    bool rxstall_at_timeout;

} data_diag_t;


/* ============================================================
 * REGISTROS GUARDADOS
 * ============================================================
 */

typedef struct
{
    mil1553_transaction_t transaction;

    data_diag_t diag;

    bool complete;

} saved_diag_t;


/* ============================================================
 * MEMORIA ESTATICA
 * ============================================================
 */

static data_diag_t active_diag;

static saved_diag_t saved_diag[BM_DIAG_MAX_SAVED];

static uint32_t saved_count = 0u;
static uint32_t saved_dropped = 0u;

static uint32_t diag_stall_transactions = 0u;

static uint32_t diag_max_poll_gap_us = 0u;
static uint32_t diag_max_read_gap_us = 0u;

static uint8_t diag_max_fifo = 0u;


/* ============================================================
 * PATRON DATA ESPERADO
 * ============================================================
 *
 * Utilizado exclusivamente para el diagnostico.
 *
 * No modifica la logica de recepcion.
 * ============================================================
 */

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

/* occurrence = repeticiones previas de este COMMAND en el transmisor.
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



/* ============================================================
 * RXSTALL
 * ============================================================
 *
 * FDEBUG.RXSTALL:
 *
 * Indica que una State Machine se bloqueo intentando
 * escribir en su FIFO RX.
 *
 * Es un flag sticky.
 *
 * Se limpia escribiendo un 1 en el bit correspondiente.
 *
 * IMPORTANTE:
 * No utilizar |= sobre FDEBUG.
 * ============================================================
 */

static inline uint32_t data_diag_stall_mask(uint sm)
{
    return 1u << (PIO_FDEBUG_RXSTALL_LSB + sm);
}


static inline void data_diag_clear_flags(void)
{
    BM_RX_PIO->fdebug =
        data_diag_stall_mask(BM_RX_SM_DATA_BC_TO_RT) |
        data_diag_stall_mask(BM_RX_SM_DATA_RT_TO_BC);
}


/* ============================================================
 * INICIAR DIAGNOSTICO
 * ============================================================
 */

static inline void data_diag_begin(uint8_t tr)
{
    active_diag = (data_diag_t){0};

    active_diag.sm =
        (tr == BUS_1553_TR_BC_TO_RT)
        ?
        BM_RX_SM_DATA_BC_TO_RT
        :
        BM_RX_SM_DATA_RT_TO_BC;
}


/* ============================================================
 * INICIAR FASE DATA
 * ============================================================
 */

static inline void data_diag_start_phase(uint64_t now_us)
{
    active_diag.phase_started = true;

    active_diag.phase_start_us = now_us;

    active_diag.last_poll_us = now_us;
}


/* ============================================================
 * DIAGNOSTICO POLLING
 * ============================================================
 *
 * Utilizamos el timestamp que ya obtiene el loop principal.
 *
 * No agregamos otra lectura del timer.
 * ============================================================
 */

static inline void data_diag_poll(uint64_t now_us)
{
    if (!active_diag.phase_started)
    {
        data_diag_start_phase(now_us);
    }

    uint32_t gap =
        (uint32_t)(
            now_us -
            active_diag.last_poll_us
        );

    if (gap > active_diag.max_poll_gap_us)
    {
        active_diag.max_poll_gap_us = gap;
    }

    active_diag.last_poll_us = now_us;
}


/* ============================================================
 * DIAGNOSTICO ANTES DE LEER FIFO
 * ============================================================
 */

static inline void data_diag_read(uint64_t now_us)
{
    uint8_t level =
        (uint8_t)
        pio_sm_get_rx_fifo_level(
            BM_RX_PIO,
            active_diag.sm
        );

    if (level > active_diag.max_fifo)
    {
        active_diag.max_fifo = level;
    }

    if (active_diag.reads == 0u)
    {
        active_diag.first_read_us =
            (uint32_t)(
                now_us -
                active_diag.phase_start_us
            );
    }
    else
    {
        uint32_t gap =
            (uint32_t)(
                now_us -
                active_diag.last_read_us
            );

        if (gap > active_diag.max_read_gap_us)
        {
            active_diag.max_read_gap_us = gap;

            active_diag.max_read_gap_at =
                active_diag.reads + 1u;
        }
    }

    active_diag.last_read_us = now_us;

    active_diag.reads++;
}


/* ============================================================
 * CAPTURAR ESTADO DE SM DATA
 * ============================================================
 */

static inline void data_diag_snapshot(void)
{
    active_diag.rxstall =
        (
            BM_RX_PIO->fdebug &
            data_diag_stall_mask(active_diag.sm)
        ) != 0u;

    active_diag.pc_end_data =
        (uint8_t)
        pio_sm_get_pc(
            BM_RX_PIO,
            active_diag.sm
        );

    active_diag.fifo_end_data =
        (uint8_t)
        pio_sm_get_rx_fifo_level(
            BM_RX_PIO,
            active_diag.sm
        );

    if (active_diag.fifo_end_data >
        active_diag.max_fifo)
    {
        active_diag.max_fifo =
            active_diag.fifo_end_data;
    }

    active_diag.data_snapshot = true;
}


/* ============================================================
 * DIAGNOSTICO AL TIMEOUT
 * ============================================================
 */

static inline void data_diag_timeout(bm_state_t state)
{
    active_diag.timeout = true;

    active_diag.timeout_state = state;

    active_diag.pc_timeout =
        (uint8_t)
        pio_sm_get_pc(
            BM_RX_PIO,
            active_diag.sm
        );

    active_diag.fifo_timeout =
        (uint8_t)
        pio_sm_get_rx_fifo_level(
            BM_RX_PIO,
            active_diag.sm
        );

    active_diag.rxstall_at_timeout =
        (
            BM_RX_PIO->fdebug &
            data_diag_stall_mask(active_diag.sm)
        ) != 0u;

    if (!active_diag.data_snapshot &&
        active_diag.phase_started)
    {
        data_diag_snapshot();
    }
}


/* ============================================================
 * NOMBRE DEL ESTADO
 * ============================================================
 */

static const char *diag_state_name(bm_state_t state)
{
    switch (state)
    {
        case BM_WAIT_COMMAND:
            return "WAIT_COMMAND";

        case BM_BC_TO_RT_DATA:
            return "BC_TO_RT_DATA";

        case BM_BC_TO_RT_STATUS:
            return "BC_TO_RT_STATUS";

        case BM_RT_TO_BC_STATUS:
            return "RT_TO_BC_STATUS";
        case BM_MODE_GUARD:
            return "MODE_GUARD";

        case BM_RT_TO_BC_DATA:
            return "RT_TO_BC_DATA";

        default:
            return "DESCONOCIDO";
    }
}


/* ============================================================
 * IDENTIFICAR DATA FALTANTES
 * ============================================================
 *
 * Este analisis se ejecuta al finalizar el ensayo.
 *
 * No consume tiempo durante la recepcion.
 * ============================================================
 */

/* Contadores de la prueba, independientes de la adquisicion PIO. */
static uint32_t test_wc_started[2][32];
static uint32_t test_wc_ok[2][32];
static uint32_t test_expected_words, test_correct_words, test_pattern_errors;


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
static void sa_print(void)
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

static bool is_test_command(const mil1553_transaction_t *t)
{
    return (t->rt_address <= 30u || (t->rt_address==BROADCAST_ADDRESS && t->tr==0u)) && t->subaddress >= 1u && t->subaddress <= 30u &&
           t->tr <= 1u && t->word_count >= 1u && t->word_count <= 32u;
}

static void print_missing_data(
    const mil1553_transaction_t *t)
{
    if (!is_test_command(t))
    {
        printf(
            "Comparacion de patron : NO APLICA\n"
        );

        return;
    }

    if (!t->data_count) { printf("Sin DATA: semilla no disponible\n"); return; }
    printf("Patron condicionado a DATA1 (semilla RX=0x%04X)\n",(unsigned)t->data[0]);
    uint32_t seen = 0u;
    uint32_t duplicate = 0u;
    uint32_t unexpected = 0u;
    uint32_t order_errors = 0u;

    int last = -1;

    for (uint8_t i = 0u;
         i < t->data_count;
         i++)
    {
        int found = -1;

        for (int j = 0; j < (int)t->word_count; j++)
        {
            if (t->data[i] ==
                (t->data[0] ^ position_mask(t->tr,t->word_count,(unsigned)j)))
            {
                found = j;

                break;
            }
        }

        if (found < 0)
        {
            unexpected++;

            printf(
                "  RX%u inesperado: 0x%04X\n",
                i + 1u,
                t->data[i]
            );

            continue;
        }

        uint32_t bit =
            1u << (unsigned)found;

        if (seen & bit)
        {
            duplicate++;
        }

        if (found <= last)
        {
            order_errors++;
        }

        seen |= bit;

        last = found;
    }

    printf(
        "DATA del patron no observados:\n"
    );

    if (seen == (UINT32_MAX >> (32u - t->word_count)))
    {
        printf("  Ninguno\n");
    }

    for (uint8_t i = 0u; i < t->word_count; i++)
    {
        if (!(seen & (1u << i)))
        {
            printf(
                "  DATA%u = 0x%04X\n",
                i + 1u,
                (t->data[0] ^ position_mask(t->tr,t->word_count,i))
            );
        }
    }

    printf(
        "Duplicados            : %lu\n",
        (unsigned long)duplicate
    );

    printf(
        "Fuera del patron      : %lu\n",
        (unsigned long)unexpected
    );

    printf(
        "Orden no creciente    : %lu\n",
        (unsigned long)order_errors
    );
}


/* ============================================================
 * MOSTRAR DIAGNOSTICO DATA
 * ============================================================
 */

static void print_data_diag(
    const saved_diag_t *record)
{
    const mil1553_transaction_t *t =
        &record->transaction;

    const data_diag_t *d =
        &record->diag;

    printf(
        "\n"
        "--- DIAGNOSTICO DATA TX %lu ---\n",
        (unsigned long)t->index
    );

    printf(
        "DATA recibidos        : %u/%u\n",
        t->data_count,
        t->word_count
    );

    printf(
        "DATA faltantes (cantidad): %u\n",
        t->word_count > t->data_count
        ?
        (unsigned)(
            t->word_count - t->data_count
        )
        :
        0u
    );

    printf(
        "SM DATA               : %u\n",
        d->sm
    );

    printf(
        "FIFO maxima observada : %u / 8\n",
        d->max_fifo
    );

    printf(
        "Inicio fase a DATA1   : %lu us\n",
        (unsigned long)d->first_read_us
    );

    printf(
        "Max intervalo polling: %lu us\n",
        (unsigned long)d->max_poll_gap_us
    );

    printf(
        "Max intervalo lecturas: %lu us (RX%u)\n",
        (unsigned long)d->max_read_gap_us,
        d->max_read_gap_at
    );

    if (d->data_snapshot)
    {
        printf(
            "RXSTALL fase DATA     : %s\n",
            d->rxstall ? "SI" : "NO"
        );

        printf(
            "PC SM DATA al cierre  : %u\n",
            d->pc_end_data
        );

        printf(
            "FIFO al cierre DATA   : %u\n",
            d->fifo_end_data
        );
    }
    else
    {
        printf(
            "Foto fase DATA        : NO DISPONIBLE\n"
        );
    }

    if (d->timeout)
    {
        printf(
            "Estado al timeout     : %s\n",
            diag_state_name(
                d->timeout_state
            )
        );

        printf(
            "PC SM DATA timeout    : %u\n",
            d->pc_timeout
        );

        printf(
            "FIFO SM DATA timeout  : %u\n",
            d->fifo_timeout
        );

        printf(
            "RXSTALL al timeout    : %s\n",
            d->rxstall_at_timeout
            ?
            "SI"
            :
            "NO"
        );
    }
    else
    {
        printf(
            "Timeout               : NO\n"
        );
    }

    printf(
        "STATUS visto por BM   : %s\n",
        t->status_seen ? "SI" : "NO"
    );

    if(!t->mode_status)print_missing_data(t);
}


/* ============================================================
 * WORD COUNT
 * ============================================================
 */

static uint8_t decode_word_count(uint8_t wc)
{
    return (wc == 0u) ? 32u : wc;
}


/* ============================================================
 * PARIDAD IMPAR
 * ============================================================
 */

static uint8_t compute_odd_parity(uint16_t word)
{
    uint8_t parity = 0u;

    for (uint8_t i = 0u; i < 16u; i++)
    {
        parity ^=
            (uint8_t)(
                (word >> i) & 0x01u
            );
    }

    return (uint8_t)(parity ^ 0x01u);
}


/* ============================================================
 * DECODIFICAR EVENTO
 * ============================================================
 */

static void decode_rx_event(
    uint32_t event,
    uint16_t *word,
    bool *parity_ok)
{
    uint32_t payload =
        event &
        MIL1553_RX_PAYLOAD_MASK;

    *word =
        (uint16_t)(
            (payload >> MIL1553_RX_WORD_SHIFT)
            &
            MIL1553_RX_WORD_MASK
        );

    uint8_t received_parity =
        (uint8_t)(
            payload &
            MIL1553_RX_PARITY_MASK
        );

    uint8_t expected_parity =
        compute_odd_parity(*word);

    *parity_ok =
        (
            received_parity ==
            expected_parity
        );
}


/* ============================================================
 * RESET TRANSACCION
 * ============================================================
 */

static void transaction_reset(
    mil1553_transaction_t *t)
{
    t->index = 0u;

    t->command = 0u;
    t->command_parity_ok = false;

    t->rt_address = 0u;
    t->tr = 0u;
    t->subaddress = 0u;
    t->word_count = 0u;
    t->mode_status = false;

    t->data_count = 0u;

    for (uint8_t i = 0u;
         i < BM_MAX_DATA_WORDS;
         i++)
    {
        t->data[i] = 0u;

        t->data_parity_ok[i] = false;
    }

    t->status = 0u;

    t->status_seen = false;
    t->status_parity_ok = false;

    t->status_rt = 0u;
    t->status_message_error = false;

    t->sequence_ok = true;
    t->valid = true;
}


/* ============================================================
 * DIRECCION
 * ============================================================
 */

static const char *direction_name(uint8_t tr)
{
    if (tr == BUS_1553_TR_BC_TO_RT)
    {
        return "BC -> RT";
    }

    return "RT -> BC";
}


/* ============================================================
 * MOSTRAR TRANSACCION
 * ============================================================
 */

static void print_transaction(
    const mil1553_transaction_t *t,
    bool complete)
{
    printf(
        "\n"
        "----------------------------------------\n"
        "BM - TRANSACCION #%lu\n"
        "----------------------------------------\n",
        (unsigned long)t->index
    );

    printf(
        "Direccion          : %s\n",
        t->mode_status?(BUS_1553_CMD_WC(t->command)==MODE_TRANSMIT_LAST_COMMAND?"MC18 TRANSMIT LAST COMMAND":
            BUS_1553_CMD_WC(t->command)==MODE_RESET_RT?"MC8 RESET RT":
            BUS_1553_CMD_WC(t->command)==MODE_SYNC?"MC1 SYNCHRONIZE":
            BUS_1553_CMD_WC(t->command)==MODE_SYNC_DATA?"MC17 SYNCHRONIZE WITH DATA":
            BUS_1553_CMD_WC(t->command)==MODE_SELF_TEST?"MC3 INITIATE SELF TEST":
            BUS_1553_CMD_WC(t->command)==MODE_INHIBIT_TF?"MC6 INHIBIT TF":
            BUS_1553_CMD_WC(t->command)==MODE_OVERRIDE_TF?"MC7 OVERRIDE TF":
            BUS_1553_CMD_WC(t->command)==MODE_TRANSMIT_VECTOR?"MC16 TRANSMIT VECTOR":
            BUS_1553_CMD_WC(t->command)==MODE_TRANSMIT_BIT?"MC19 TRANSMIT BIT":"MC2 TRANSMIT STATUS"):direction_name(t->tr)
    );

    printf(
        "COMMAND            : 0x%04X\n",
        t->command
    );

    printf(
        "COMMAND paridad    : %s\n",
        t->command_parity_ok
        ?
        "OK"
        :
        "ERROR"
    );

    printf(
        "RT                 : %u\n",
        t->rt_address
    );

    printf(
        "T/R                : %u\n",
        t->tr
    );

    printf(
        "Subaddress         : %u\n",
        t->subaddress
    );

    printf(
        t->mode_status?"Mode Code          : %u\n":"Word Count         : %u\n",
        t->mode_status?(unsigned)BUS_1553_CMD_WC(t->command):(unsigned)t->word_count
    );

    printf(
        "DATA recibidos     : %u/%u\n",
        t->data_count,
        t->word_count
    );

    printf("\nDATA:\n");

    for (uint8_t i = 0u;
         i < t->data_count;
         i++)
    {
        printf(
            "  DATA%-2u          : 0x%04X   paridad %s\n",
            (unsigned int)(i + 1u),
            t->data[i],
            t->data_parity_ok[i]
            ?
            "OK"
            :
            "ERROR"
        );
    }

    printf("\n");

    if (t->status_seen)
    {
        printf(
            "STATUS             : 0x%04X\n",
            t->status
        );

        printf(
            "STATUS RT          : %u\n",
            t->status_rt
        );

        printf(
            "STATUS paridad     : %s\n",
            t->status_parity_ok
            ?
            "OK"
            :
            "ERROR"
        );

        printf(
            "Message Error      : %u\n",
            t->status_message_error
            ?
            1u
            :
            0u
        );
    }
    else
    {
        printf(
            "STATUS             : NO RECIBIDO\n"
        );
    }

    printf(
        "\n"
        "Secuencia          : %s\n",
        t->sequence_ok
        ?
        "OK"
        :
        "ERROR"
    );

    printf(
        "Completa           : %s\n",
        complete
        ?
        "SI"
        :
        "NO"
    );

    printf(
        "Transaccion valida : %s\n",
        t->valid
        ?
        "SI"
        :
        "NO"
    );

    printf(
        "----------------------------------------\n"
    );
}


/* ============================================================
 * PORCENTAJE
 * ============================================================
 */

static void print_rate(
    const char *name,
    uint32_t correct,
    uint32_t expected)
{
    uint32_t scaled = 0u;

    if (expected != 0u)
    {
        scaled =
            (uint32_t)(
                ((uint64_t)correct * 100000ull)
                /
                expected
            );
    }

    printf(
        "%s: %lu.%03lu %%\n",
        name,
        (unsigned long)(scaled / 1000u),
        (unsigned long)(scaled % 1000u)
    );
}


/* ============================================================
 * FINALIZAR TRANSACCION
 * ============================================================
 *
 * IMPORTANTE:
 *
 * No se imprime durante la captura.
 *
 * Guardamos las primeras transacciones y las invalidas
 * en memoria RAM.
 * ============================================================
 */

static unsigned test_passes, test_silence_ok, test_reply_ok;
static unsigned broadcast_seen,broadcast_ok,broadcast_words,broadcast_status;
static bool test_verdict[TEST_TRANSACTIONS];
typedef struct {unsigned seen,ok,individual_ok,broadcast_ok,foreign_ok,missing,unexpected_status,extra_data,extra_cs;} tf_mode_stats_t;
static tf_mode_stats_t tf_stats[2];
static unsigned mc1_seen,mc1_ok,mc1_individual_ok,mc1_broadcast_ok,mc1_foreign_ok,mc1_missing,mc1_unexpected_status,mc1_extra_data,mc1_extra_cs;
static unsigned mc17_seen,mc17_ok,mc17_individual_ok,mc17_broadcast_ok,mc17_foreign_ok,mc17_missing,mc17_unexpected_status,mc17_extra_cs,mc17_words,mc17_missing_data,mc17_extra_data,mc17_wrong_data;
static unsigned mc3_seen,mc3_ok,mc3_individual_ok,mc3_broadcast_ok,mc3_foreign_ok,mc3_missing,mc3_unexpected_status,mc3_extra_data,mc3_extra_cs;
static unsigned mc16_seen,mc16_ok,mc16_individual_ok,mc16_foreign_ok,mc16_missing,mc16_unexpected_status,mc16_words,mc16_missing_data,mc16_extra_data,mc16_wrong_bit,mc16_extra_cs;
static unsigned mc19_seen,mc19_ok,mc19_individual_ok,mc19_foreign_ok,mc19_missing,mc19_unexpected_status,mc19_words,mc19_missing_data,mc19_extra_data,mc19_wrong_bit,mc19_extra_cs;
static unsigned probes_ok;
static unsigned mc8_seen,mc8_ok,mc8_individual_ok,mc8_broadcast_ok,mc8_foreign_ok,mc8_missing,mc8_unexpected_status,mc8_extra_data,mc8_extra_cs;
static unsigned mc2_seen,mc2_ok,mc2_bcr0,mc2_bcr1,mc2_missing,mc2_extra_data,mc2_extra_cs;
static unsigned mc18_seen,mc18_ok,mc18_bcr0,mc18_bcr1,mc18_missing,mc18_extra_data,mc18_extra_cs,mc18_missing_data,mc18_data_words,mc18_last_mismatch;

static void finish_transaction(
    mil1553_transaction_t *t,
    bm_stats_t *stats,
    bool complete)
{
    /* Comparar el patron al CIERRE, no durante la recepcion DATA.
     * Solo para el ensayo RT20/SA1..30; otros mensajes mantienen
     * la semantica de validez de protocolo existente.
     */
    if(t->mode_status){
        const bool is18=BUS_1553_CMD_WC(t->command)==MODE_TRANSMIT_LAST_COMMAND;
        const bool is8=BUS_1553_CMD_WC(t->command)==MODE_RESET_RT;
        const bool is1=BUS_1553_CMD_WC(t->command)==MODE_SYNC;
        const bool is17=BUS_1553_CMD_WC(t->command)==MODE_SYNC_DATA;
        const bool is3=BUS_1553_CMD_WC(t->command)==MODE_SELF_TEST;
        const bool is19=BUS_1553_CMD_WC(t->command)==MODE_TRANSMIT_BIT;
        const bool is16=BUS_1553_CMD_WC(t->command)==MODE_TRANSMIT_VECTOR;
        const bool is_tf=BUS_1553_CMD_WC(t->command)==MODE_INHIBIT_TF||BUS_1553_CMD_WC(t->command)==MODE_OVERRIDE_TF;
        const bool expect_status=!(is8||is1||is17||is3||is19||is16||is_tf) || t->rt_address==TEST_RT_ADDRESS;
        const bool has_data=is18||is17||((is19||is16)&&expect_status);
        bool scheduled=t->index>=1u && t->index<=TEST_TRANSACTIONS &&
                       scheduled_case(t->index)->bcr>=0 &&
                       t->command==scheduled_command(t->index);
        const test_case_t *c=scheduled?scheduled_case(t->index):NULL;
        uint16_t expected=BUS_1553_STATUS_MAKE(t->rt_address,false);
        if(c){if(c->bcr)expected|=STATUS_BCR_MASK;expected|=c->flags;}
        const bool data_match=!has_data || (c && t->data_count==1u &&
                            t->data_parity_ok[0] && t->data[0]==c->last);
        bool status_ok=expect_status?(t->status_seen && t->status_parity_ok && t->status==expected):!t->status_seen;
        bool pass=scheduled && complete && t->valid && status_ok &&
                  t->data_count==(has_data?1u:0u) && data_match && !active_diag.rxstall;
        if(t->index>=1u && t->index<=TEST_TRANSACTIONS)test_verdict[t->index-1u]=pass;
        if(is18){
            mc18_seen++;
            if(!t->status_seen)mc18_missing++;
            mc18_data_words+=t->data_count;
            if(!t->data_count)mc18_missing_data++;
            else {
                mc18_extra_data+=t->data_count-1u;
                if(c && t->data[0]!=c->last)mc18_last_mismatch++;
            }
            if(pass){
                mc18_ok++;test_passes++;
                if(t->status&STATUS_BCR_MASK)mc18_bcr1++;else mc18_bcr0++;
            }
        }else if(is1){
            mc1_seen++;
            if(expect_status && !t->status_seen)mc1_missing++;
            if(!expect_status && t->status_seen)mc1_unexpected_status++;
            mc1_extra_data+=t->data_count;
            if(pass){
                mc1_ok++;test_passes++;
                if(expect_status)mc1_individual_ok++;
                else if(t->rt_address==BROADCAST_ADDRESS)mc1_broadcast_ok++;
                else mc1_foreign_ok++;
            }
        }else if(is17){
            mc17_seen++;mc17_words+=t->data_count;
            if(expect_status && !t->status_seen)mc17_missing++;
            if(!expect_status && t->status_seen)mc17_unexpected_status++;
            if(!t->data_count)mc17_missing_data++;
            else{
                mc17_extra_data+=t->data_count-1u;
                if(!c || t->data[0]!=c->last || !t->data_parity_ok[0])mc17_wrong_data++;
            }
            if(pass){
                mc17_ok++;test_passes++;
                if(expect_status)mc17_individual_ok++;
                else if(t->rt_address==BROADCAST_ADDRESS)mc17_broadcast_ok++;
                else mc17_foreign_ok++;
            }
        }else if(is3){
            mc3_seen++;
            if(expect_status&&!t->status_seen)mc3_missing++;
            if(!expect_status&&t->status_seen)mc3_unexpected_status++;
            mc3_extra_data+=t->data_count;
            if(pass){mc3_ok++;test_passes++;
                if(expect_status)mc3_individual_ok++;
                else if(t->rt_address==BROADCAST_ADDRESS)mc3_broadcast_ok++;
                else mc3_foreign_ok++;
            }
        }else if(is16){
            mc16_seen++;mc16_words+=t->data_count;
            if(expect_status&&!t->status_seen)mc16_missing++;
            if(!expect_status&&t->status_seen)mc16_unexpected_status++;
            if(has_data&&!t->data_count)mc16_missing_data++;
            if(t->data_count>(has_data?1u:0u))mc16_extra_data+=t->data_count-(has_data?1u:0u);
            if(has_data&&t->data_count&&(!c||t->data[0]!=c->last||!t->data_parity_ok[0]))mc16_wrong_bit++;
            if(pass){mc16_ok++;test_passes++;if(expect_status)mc16_individual_ok++;else mc16_foreign_ok++;}
        }else if(is19){
            mc19_seen++;mc19_words+=t->data_count;
            if(expect_status&&!t->status_seen)mc19_missing++;
            if(!expect_status&&t->status_seen)mc19_unexpected_status++;
            if(has_data&&!t->data_count)mc19_missing_data++;
            if(t->data_count>(has_data?1u:0u))mc19_extra_data+=t->data_count-(has_data?1u:0u);
            if(has_data&&t->data_count&&(!c||t->data[0]!=c->last||!t->data_parity_ok[0]))mc19_wrong_bit++;
            if(pass){mc19_ok++;test_passes++;if(expect_status)mc19_individual_ok++;else mc19_foreign_ok++;}
        }else if(is_tf){
            tf_mode_stats_t *s=&tf_stats[BUS_1553_CMD_WC(t->command)==MODE_OVERRIDE_TF];
            s->seen++;
            if(expect_status&&!t->status_seen)s->missing++;
            if(!expect_status&&t->status_seen)s->unexpected_status++;
            s->extra_data+=t->data_count;
            if(pass){s->ok++;test_passes++;
                if(expect_status)s->individual_ok++;
                else if(t->rt_address==BROADCAST_ADDRESS)s->broadcast_ok++;
                else s->foreign_ok++;
            }
        }else if(is8){
            mc8_seen++;
            if(expect_status && !t->status_seen)mc8_missing++;
            if(!expect_status && t->status_seen)mc8_unexpected_status++;
            mc8_extra_data+=t->data_count;
            if(pass){
                mc8_ok++;test_passes++;
                if(expect_status)mc8_individual_ok++;
                else if(t->rt_address==BROADCAST_ADDRESS)mc8_broadcast_ok++;
                else mc8_foreign_ok++;
            }
        }else{
            mc2_seen++;
            if(!t->status_seen)mc2_missing++;
            mc2_extra_data+=t->data_count;
            if(pass){
                mc2_ok++;test_passes++;
                if(t->status&STATUS_BCR_MASK)mc2_bcr1++;else mc2_bcr0++;
            }
        }
        if(!pass)t->valid=false;
    }
    else if (is_test_command(t))
    {
        unsigned tr = t->tr;
        unsigned wc = t->word_count;
        test_wc_started[tr][wc - 1u]++;
        test_expected_words += (tr==0u || t->rt_address==TEST_RT_ADDRESS) ? wc : 0u;
        signature_add(tr,t->command,t->data,t->data_count);
        uint16_t sync_expected[3];
        bool probe=sync_probe_expected(t->index,sync_expected);
        for (unsigned i = 0; i < t->data_count && i < wc; i++)
        {
            if (t->data[i] != (probe && i<3u?sync_expected[i]:(t->data[0] ^ position_mask(t->tr,t->word_count,i))))
            {
                test_pattern_errors++;
                t->valid = false;
            }
            else if (t->data_parity_ok[i])
                test_correct_words++;
        }
        const test_case_t *expected_case=(t->index>=1u && t->index<=TEST_TRANSACTIONS)?scheduled_case(t->index):NULL;
        if(expected_case && t->tr==0u && (t->subaddress==TF_FAULT_SA||t->subaddress==SR_SET_SA||t->subaddress==SR_ACK_SA) && wc==1u &&
           (t->data_count!=1u || t->data[0]!=expected_case->last))t->valid=false;
        if(expected_case && t->index>348u && (t->data_count!=1u || t->data[0]!=expected_case->last))t->valid=false;
        if (t->status_seen && t->status != (BUS_1553_STATUS_MAKE(t->rt_address, false)|(expected_case?expected_case->flags:0u)))
            t->valid = false;
        bool broadcast = t->rt_address==BROADCAST_ADDRESS && tr==0u;
        if(broadcast && (t->status_seen || active_diag.rxstall))t->valid=false;
        bool test_valid = complete && t->valid && t->data_count == wc &&
                          (broadcast ? !t->status_seen : t->status_seen);
        if(broadcast){
            broadcast_seen++;
            broadcast_words+=t->data_count;
            if(test_valid)broadcast_ok++;
            if(t->status_seen)broadcast_status++;
        }
        if (test_valid)
            test_wc_ok[tr][wc - 1u]++;
        sa_record(tr,t->subaddress,wc,test_valid);
        bool expected_reply = t->rt_address == TEST_RT_ADDRESS;
        bool quiet = !complete && t->valid && !t->status_seen &&
                     t->data_count == (tr==0u ? wc : 0u);
        bool scheduled = false;
        if (t->index >= 1u && t->index <= TEST_TRANSACTIONS) {
            scheduled=scheduled_case(t->index)->bcr<0 &&
                      t->command==scheduled_command(t->index);
            test_verdict[t->index-1u]=scheduled && ((expected_reply || broadcast)?test_valid:quiet);
            if(test_verdict[t->index-1u]) {
                test_passes++;
                if(probe)probes_ok++;
                if(expected_reply)test_reply_ok++;else if(!broadcast)test_silence_ok++;
            }
        }
    }

    if (!complete)
    {
        t->valid = false;

        t->sequence_ok = false;
    }

    if (complete)
    {
        stats->transactions_completed++;
    }

    if (t->valid)
    {
        stats->transactions_valid++;

        if (t->tr == BUS_1553_TR_BC_TO_RT)
        {
            stats->bc_to_rt_valid++;
        }
        else
        {
            stats->rt_to_bc_valid++;
        }
    }
    else
    {
        stats->transactions_invalid++;
    }


    /* Estadisticas de diagnostico. */

    if (active_diag.rxstall)
    {
        diag_stall_transactions++;
    }

    if (active_diag.max_fifo > diag_max_fifo)
    {
        diag_max_fifo =
            active_diag.max_fifo;
    }

    if (active_diag.max_poll_gap_us >
        diag_max_poll_gap_us)
    {
        diag_max_poll_gap_us =
            active_diag.max_poll_gap_us;
    }

    if (active_diag.max_read_gap_us >
        diag_max_read_gap_us)
    {
        diag_max_read_gap_us =
            active_diag.max_read_gap_us;
    }


    /* Guardar solamente registros de interes. */

    if ((t->index <= PRINT_FIRST_TRANSACTIONS) ||
        (!t->valid))
    {
        if (saved_count < BM_DIAG_MAX_SAVED)
        {
            saved_diag[saved_count].transaction =
                *t;

            saved_diag[saved_count].diag =
                active_diag;

            saved_diag[saved_count].complete =
                complete;

            saved_count++;
        }
        else
        {
            saved_dropped++;
        }
    }
}


/* ============================================================
 * PROCESAR STATUS
 * ============================================================
 */

static void process_status(
    mil1553_transaction_t *t,
    bm_stats_t *stats,
    uint16_t word,
    bool parity_ok)
{
    t->status = word;

    t->status_seen = true;

    t->status_parity_ok = parity_ok;

    t->status_rt =
        BUS_1553_STATUS_RT(word);

    t->status_message_error =
        (
            BUS_1553_STATUS_MSG_ERROR(word)
            !=
            0u
        );

    if (!parity_ok)
    {
        stats->status_parity_errors++;

        t->valid = false;
    }

    if (t->status_rt != t->rt_address)
    {
        stats->status_rt_mismatch++;

        t->valid = false;
    }

    if (t->status_message_error)
    {
        stats->status_message_error++;
    }
}


/* ============================================================
 * PROCESAR DATA
 * ============================================================
 */

static void process_data(
    mil1553_transaction_t *t,
    bm_stats_t *stats,
    uint16_t word,
    bool parity_ok)
{
    if (t->data_count >= BM_MAX_DATA_WORDS)
    {
        stats->sequence_errors++;

        t->sequence_ok = false;

        t->valid = false;

        return;
    }

    uint8_t position =
        t->data_count;

    t->data[position] =
        word;

    t->data_parity_ok[position] =
        parity_ok;

    t->data_count++;

    stats->data_words_received++;

    if (!parity_ok)
    {
        stats->data_parity_errors++;

        t->valid = false;
    }
}


/* ============================================================
 * MONITOREAR P DESPUES DEL ULTIMO DATA
 * ============================================================
 *
 * Conservamos la estrategia que funciona actualmente.
 *
 * Rearme rapido SM0 y ventana de 200 us.
 * ============================================================
 */

static edge_diag_t monitor_p_after_last_data(
    uint8_t pc_before_rearm,
    uint8_t pc_after_rearm)
{
    edge_diag_t d = {0};

    d.pc_before_rearm =
        pc_before_rearm;

    d.pc_after_rearm =
        pc_after_rearm;


    /* Nivel inicial de BUS_PIN_P. */

    uint8_t previous =
        gpio_get(BUS_PIN_P)
        ?
        1u
        :
        0u;

    d.initial_level =
        previous;

    uint64_t start_us =
        time_us_64();


    /* Ventana de observacion. */

    while ((time_us_64() - start_us)
           <
           EDGE_MONITOR_WINDOW_US)
    {
        uint8_t current =
            gpio_get(BUS_PIN_P)
            ?
            1u
            :
            0u;

        if (current != previous)
        {
            d.edges++;

            previous = current;
        }
    }

    d.final_level =
        previous;

    d.pc_after_window =
        (uint8_t)
        pio_sm_get_pc(
            BM_RX_PIO,
            BM_RX_SM_CMD
        );

    d.fifo_after_window =
        (uint8_t)
        pio_sm_get_rx_fifo_level(
            BM_RX_PIO,
            BM_RX_SM_CMD
        );

    return d;
}


/* ============================================================
 * MAIN
 * ============================================================
 */

/* Arranque por USB: no habilitar el PIO antes de alimentar las tres Pico.
 * La PC envia I para inicializar. Solo BC espera S para arrancar el ensayo.
 * Sin comandos por el USB no hay trafico de prueba.
 * Se conservan las primeras 189 y se agregan 42 para MC1/MC17. */

#define NEG_CAP 200u
typedef struct {
    uint16_t cmd,status,value;
    unsigned cs,n_data;
    bool cp,sp,dp,ordered,stall;
} reject_obs_t;
static reject_obs_t reject_obs[NEG_CAP];
static unsigned reject_n=0,dropped_neg=0;
static void capture_reject(uint16_t cmd,bool cp)
{
    reject_obs_t r={.cmd=cmd,.cp=cp,.sp=true,.dp=true,.ordered=true};
    unsigned tr=BUS_1553_CMD_TR(cmd),sa=BUS_1553_CMD_SUB(cmd),field=BUS_1553_CMD_WC(cmd);
    bool direct=tr==0u && ((sa!=0u && sa!=31u)||field>=16u);
    unsigned wc=(sa==0u || sa==31u)?1u:(field?field:32u);
    if(!direct)mil1553_rx_select_rt_to_bc();
    uint64_t start=time_us_64();
    while(time_us_64()-start<BM_WORD_TIMEOUT_US){
        if(direct?mil1553_rx_data_bc_to_rt_available():mil1553_rx_data_rt_to_bc_available()){
            uint32_t e=direct?mil1553_rx_get_data_bc_to_rt():mil1553_rx_get_data_rt_to_bc();
            if(direct && r.n_data+1u==wc)mil1553_rx_cmd_status_rearm();
            uint16_t w;bool par;decode_rx_event(e,&w,&par);
            if(!r.n_data)r.value=w;
            r.n_data++;r.dp &= par;
            r.ordered &= direct?r.cs==0u:r.cs!=0u;
        }
        if(mil1553_rx_cmd_status_available()){
            uint16_t w;bool par;decode_rx_event(mil1553_rx_get_cmd_status(),&w,&par);
            if(!r.cs)r.status=w;
            r.cs++;r.sp &= par;
        }
        tight_loop_contents();
    }
    r.stall=(BM_RX_PIO->fdebug & ((1u << (PIO_FDEBUG_RXSTALL_LSB+BM_RX_SM_CMD)) | (1u << (PIO_FDEBUG_RXSTALL_LSB+1u)) | (1u << (PIO_FDEBUG_RXSTALL_LSB+2u))))!=0u;
    if(reject_n<NEG_CAP)reject_obs[reject_n++]=r;else dropped_neg++;
    mil1553_rx_clear();data_diag_clear_flags();
}
static void print_rejects(void)
{
    printf("\n--- ENSAYO RECHAZOS (captura pasiva, separado de regresion 540) ---\n");
    for(unsigned i=0;i<reject_n;i++){
        const reject_obs_t *r=&reject_obs[i];
        printf("NEG BM TX %u | CMD=%04X | CP=%u | CS=%u | STATUS=%04X | SP=%u | DATA=%u | VALUE=%04X | DP=%u | ORDER=%u | STALL=%u\n",
            TEST_TRANSACTIONS+i+1u,(unsigned)r->cmd,r->cp,r->cs,(unsigned)r->status,r->sp,r->n_data,(unsigned)r->value,r->dp,r->ordered,r->stall);
    }
    printf("NEG BM observados: %u/%u\nNEG BM descartados: %u\n",reject_n,NEG_CAP,dropped_neg);
}

static void esperar_orden_usb(int orden)
{
    for (;;) {
        printf("ARRANQUE BM ESPERA %c\n", orden);
        if (getchar_timeout_us(500000u) == orden) return;
    }
}

int main(void)
{
    /* ========================================================
     * CLOCK
     * ========================================================
     */

    set_sys_clock_khz(
        120000,
        true
    );

    stdio_init_all();
    esperar_orden_usb('I');
    sleep_ms(3000);


    /* ========================================================
     * INICIALIZACION RX
     * ========================================================
     */

    mil1553_rx_init();

    mil1553_rx_clear();

    data_diag_clear_flags();


    /* ========================================================
     * WARM-UP SM0
     * ========================================================
     */

    printf(
        "\nWarm-up SM0: %u rearme(s)\n",
        SM0_WARMUP_COUNT
    );

    for (uint32_t i = 0u;
         i < SM0_WARMUP_COUNT;
         i++)
    {
        mil1553_rx_cmd_status_rearm();
    }

    mil1553_rx_clear();

    data_diag_clear_flags();

    sleep_ms(100);


    /* ========================================================
     * CABECERA
     * ========================================================
     */

    printf(
        "\n"
        "========================================\n"
        "BM - TEST DIAG STATUS 230 / MC16 SR / MC6 MC7 TF / MC3 MC19 BIT / MC1 MC17 SYNC / MC8 / MC18 / MC2 / BROADCAST\n"
        "========================================\n"
        "Test                 : BIDIRECCIONAL\n"
        "Transacciones        : %lu\n"
        "RT activo esperado   : 7; broadcast: 31 (sin STATUS)\n"
        "SA                   : 1..30\n"
        "WC                   : 1..32\n"
        "Patron DATA          : Semilla DATA1 + mascara por direccion, WC y posicion\n"
        "Delay RT STATUS      : 8 us\n"
        "Ventana GPIO P       : %llu us\n"
        "Warm-up SM0          : %u rearme(s)\n"
        "Rearme SM0 ultimo DATA: HABILITADO\n"
        "Fix timeout          : HABILITADO\n"
        "CLKDIV sync          : HABILITADO\n"
        "Diagnostico DATA     : FIFO / RXSTALL / TIMING\n"
        "Impresion de detalle : DIFERIDA\n"
        "========================================\n\n",
        (unsigned long)TEST_TRANSACTIONS,
        (unsigned long long)EDGE_MONITOR_WINDOW_US,
        SM0_WARMUP_COUNT
    );


    /* ========================================================
     * ESTADO
     * ========================================================
     */

    bm_state_t state =
        BM_WAIT_COMMAND;

    mil1553_transaction_t transaction;

    transaction_reset(&transaction);


    /* ========================================================
     * ESTADISTICAS
     * ========================================================
     */

    bm_stats_t stats = {0};


    /* ========================================================
     * DIAGNOSTICO FISICO
     * ========================================================
     *
     * Memoria estatica para no ocupar la pila.
     * ========================================================
     */

    static edge_diag_t edge_diag[TEST_TRANSACTIONS] =
        {0};

    bool diag_early=false;
    static bool diag_early_applied[96u]={false};
    uint32_t total_edges = 0u;

    uint32_t transactions_with_edges = 0u;

    uint32_t transactions_without_edges = 0u;

    uint32_t fifo_nonzero_after_window = 0u;

    uint32_t min_edges = UINT32_MAX;

    uint32_t max_edges = 0u;


    /* ========================================================
     * CONTROL DE TIEMPO
     * ========================================================
     */

    bool test_started = false;

    bool report_done = false;

    uint64_t last_word_us =
        time_us_64();

    uint64_t last_activity_us =
        time_us_64();


    /* ========================================================
     * LOOP PRINCIPAL
     * ========================================================
     */

    printf("ARRANQUE BM ARMADO\n");
    while (true)
    {
        uint64_t now_us =
            time_us_64();


        /* ====================================================
         * WAIT COMMAND
         * ====================================================
         */

        if (state == BM_WAIT_COMMAND)
        {
            if (mil1553_rx_cmd_status_available())
            {
                uint32_t event =
                    mil1553_rx_get_cmd_status();

                uint16_t word = 0u;

                bool parity_ok = false;

                decode_rx_event(
                    event,
                    &word,
                    &parity_ok
                );

                test_started = true;

                last_activity_us = now_us;


                /* El observador crudo del sufijo no presupone legalidad
                   ni espera un STATUS para registrar un comando. */
                if(stats.transactions_started>=TEST_TRANSACTIONS){
                    capture_reject(word,parity_ok);
                    last_word_us=last_activity_us=time_us_64();
                    continue;
                }

                /* Validar paridad del COMMAND. */

                if (!parity_ok)
                {
                    stats.command_parity_errors++;

                    mil1553_rx_clear();

                    data_diag_clear_flags();

                    continue;
                }


                /* Decodificar COMMAND. */

                uint8_t rt =
                    BUS_1553_CMD_RT(word);

                uint8_t tr =
                    BUS_1553_CMD_TR(word);

                uint8_t subaddress =
                    BUS_1553_CMD_SUB(word);

                uint8_t wc =
                    decode_word_count(
                        BUS_1553_CMD_WC(word)
                    );


                /* SA 0 y 31 identifican mode codes; campo bajo no es WC.
                 * MC2/MC8 sin DATA, MC18 con un DATA; MC8 admite broadcast. */
                const bool is_mode=(subaddress==0u || subaddress==31u);
                const unsigned mc=BUS_1553_CMD_WC(word);
                const bool mode_status=is_mode &&
                    ((tr==BUS_1553_TR_RT_TO_BC && (mc==MODE_RESET_RT || mc==MODE_SYNC || mc==MODE_SELF_TEST || mc==MODE_INHIBIT_TF || mc==MODE_OVERRIDE_TF ||
                       (rt!=BROADCAST_ADDRESS && (mc==MODE_TRANSMIT_STATUS || mc==MODE_TRANSMIT_LAST_COMMAND || mc==MODE_TRANSMIT_BIT || mc==MODE_TRANSMIT_VECTOR)))) ||
                     (tr==BUS_1553_TR_BC_TO_RT && mc==MODE_SYNC_DATA));
                const bool mode_quiet=mode_status && (mc==MODE_RESET_RT||mc==MODE_SYNC||mc==MODE_SELF_TEST||mc==MODE_TRANSMIT_BIT||mc==MODE_TRANSMIT_VECTOR||mc==MODE_INHIBIT_TF||mc==MODE_OVERRIDE_TF) && rt!=TEST_RT_ADDRESS;
                if (is_mode && !mode_status)
                {
                    stats.unsupported_mode_codes++;

                    mil1553_rx_clear();

                    data_diag_clear_flags();

                    continue;
                }


                /* Seleccionar DATA antes de preparar el diagnostico.
                 * BC -> RT: SM1 ya esta activa, no tocarla.
                 * RT -> BC: SM2 espera IRQ de STATUS.
                 */
                if (tr == BUS_1553_TR_RT_TO_BC && !mode_quiet)
                {
                    mil1553_rx_select_rt_to_bc();
                }

                /* Iniciar transaccion. */

                transaction_reset(
                    &transaction
                );

                stats.transactions_started++;

                transaction.index =
                    stats.transactions_started;

                transaction.command =
                    word;
                /* Preparar la variante al recibir COMMAND; no calcular modulo
                   durante el intervalo entre DATA y STATUS. */
                diag_early=transaction.index>=350u && transaction.index<=540u &&
                           !(transaction.index&1u) && word==0x3821u &&
                           (((transaction.index-350u)/2u)%24u)>=12u;

                transaction.command_parity_ok =
                    true;

                transaction.rt_address =
                    rt;

                transaction.tr =
                    tr;

                transaction.subaddress =
                    subaddress;

                transaction.word_count =
                    mode_status?((mc==MODE_TRANSMIT_LAST_COMMAND||mc==MODE_SYNC_DATA||((mc==MODE_TRANSMIT_BIT||mc==MODE_TRANSMIT_VECTOR)&&rt==TEST_RT_ADDRESS))?1u:0u):wc;
                transaction.mode_status=mode_status;


                /* Iniciar diagnostico. */

                data_diag_begin(mode_quiet?BUS_1553_TR_BC_TO_RT:tr);

                last_word_us =
                    now_us;


                /* Seleccionar direccion. */

                if (tr == BUS_1553_TR_BC_TO_RT)
                {
                    stats.bc_to_rt_started++;

                    data_diag_start_phase(
                        now_us
                    );

                    state =
                        BM_BC_TO_RT_DATA;
                }
                else
                {
                    stats.rt_to_bc_started++;

                    if(mode_quiet){
                        /* En este banco solo responde RT7. Vigilar silencio completo. */
                        data_diag_start_phase(now_us);
                        state=BM_MODE_GUARD;
                    }else state=BM_RT_TO_BC_STATUS;
                }
            }
        }


        /* ====================================================
         * BC -> RT : DATA
         * ====================================================
         */

        else if (state == BM_BC_TO_RT_DATA)
        {
            /* Medir demora entre iteraciones. */

            data_diag_poll(now_us);

            if (mil1553_rx_data_bc_to_rt_available())
            {
                uint8_t pc_before = 0u;
                uint8_t pc_after = 0u;
                /* Variante experimental: WC1. SM1 ya tiene DATA en FIFO.
                   Rearmar solamente SM0 antes de medir/leer SM1. */
                if(diag_early){
                    pc_before=(uint8_t)pio_sm_get_pc(BM_RX_PIO,BM_RX_SM_CMD);
                    mil1553_rx_cmd_status_rearm();
                    pc_after=(uint8_t)pio_sm_get_pc(BM_RX_PIO,BM_RX_SM_CMD);
                }
                /* Medir FIFO antes de retirar DATA. */
                data_diag_read(now_us);

                uint32_t event =
                    mil1553_rx_get_data_bc_to_rt();

                /* Identificar ultimo DATA antes de procesarlo. */
                const bool last_data =
                    ((unsigned)transaction.data_count + 1u >=
                    transaction.word_count);

                /* Variante de referencia: rearme tras retirar DATA. */
                if (last_data && !diag_early)
                {
                    pc_before = (uint8_t)pio_sm_get_pc(
                        BM_RX_PIO,
                        BM_RX_SM_CMD
                    );

                    mil1553_rx_cmd_status_rearm();

                    pc_after = (uint8_t)pio_sm_get_pc(
                        BM_RX_PIO,
                        BM_RX_SM_CMD
                    );
                }

                uint16_t word = 0u;

                bool parity_ok = false;

                decode_rx_event(
                    event,
                    &word,
                    &parity_ok
                );

                process_data(
                    &transaction,
                    &stats,
                    word,
                    parity_ok
                );

                last_word_us =
                    now_us;

                last_activity_us =
                    now_us;


                /* ============================================
                 * ULTIMO DATA RECIBIDO
                 * ============================================
                 */

                if (transaction.data_count >=
                    transaction.word_count)
                {
                    /*
                     * Capturar estado de SM DATA.
                     *
                     * RXSTALL, FIFO y PC.
                     */

                    data_diag_snapshot();


                    /* Estado SM0 antes del rearme. */

                    /* Diagnostico fisico posterior al rearme. */

                    edge_diag_t d =
                        monitor_p_after_last_data(
                            pc_before,
                            pc_after
                        );


                    /* Guardar diagnostico BUS_PIN_P. */

                    if ((transaction.index >= 1u) &&
                        (transaction.index <=
                         TEST_TRANSACTIONS))
                    {
                        edge_diag[
                            transaction.index - 1u
                        ] = d;
                    }

                    if(diag_early)
                        diag_early_applied[(transaction.index-350u)/2u]=true;
                    total_edges +=
                        d.edges;

                    if (d.edges > 0u)
                    {
                        transactions_with_edges++;
                    }
                    else
                    {
                        transactions_without_edges++;
                    }

                    if (d.edges < min_edges)
                    {
                        min_edges = d.edges;
                    }

                    if (d.edges > max_edges)
                    {
                        max_edges = d.edges;
                    }

                    if (d.fifo_after_window > 0u)
                    {
                        fifo_nonzero_after_window++;
                    }


                    /*
                     * IMPORTANTE:
                     *
                     * No imprimir nada en este punto.
                     *
                     * Los resultados estan guardados
                     * en memoria RAM.
                     */

                    state = transaction.mode_status?BM_MODE_GUARD:BM_BC_TO_RT_STATUS;

                    last_word_us =
                        time_us_64();

                    last_activity_us =
                        last_word_us;
                }
            }
        }


        /* ====================================================
         * BC -> RT : STATUS
         * ====================================================
         */

        else if (state == BM_BC_TO_RT_STATUS)
        {
            if (mil1553_rx_cmd_status_available())
            {
                uint32_t event =
                    mil1553_rx_get_cmd_status();

                uint16_t word = 0u;

                bool parity_ok = false;

                decode_rx_event(
                    event,
                    &word,
                    &parity_ok
                );

                process_status(
                    &transaction,
                    &stats,
                    word,
                    parity_ok
                );

                last_activity_us =
                    now_us;


                /* Finalizar transaccion. */

                finish_transaction(
                    &transaction,
                    &stats,
                    true
                );


                /* Rearme DATA existente. */

                mil1553_rx_data_rearm();

                data_diag_clear_flags();

                transaction_reset(
                    &transaction
                );

                state =
                    BM_WAIT_COMMAND;

                last_word_us =
                    time_us_64();

                last_activity_us =
                    last_word_us;
            }
        }


        /* ====================================================
         * RT -> BC : STATUS
         * ====================================================
         */

        else if (state == BM_RT_TO_BC_STATUS)
        {
            if (mil1553_rx_cmd_status_available())
            {
                uint32_t event =
                    mil1553_rx_get_cmd_status();

                uint16_t word = 0u;

                bool parity_ok = false;

                decode_rx_event(
                    event,
                    &word,
                    &parity_ok
                );

                process_status(
                    &transaction,
                    &stats,
                    word,
                    parity_ok
                );

                last_word_us =
                    now_us;

                last_activity_us =
                    now_us;

                data_diag_start_phase(
                    now_us
                );

                state = transaction.mode_status?BM_MODE_GUARD:BM_RT_TO_BC_DATA;
            }
        }


        /* ====================================================
         * RT -> BC : DATA
         * ====================================================
         */

        else if (state == BM_MODE_GUARD)
        {
            /* Ventana completa: MC2/MC8 requieren cero DATA; MC18 uno.
             * Para MC8 sin STATUS se observa SM1 directo y CMD/STATUS. */
            data_diag_poll(now_us);
            const unsigned mc=BUS_1553_CMD_WC(transaction.command);
            const bool quiet_mode=(mc==MODE_RESET_RT||mc==MODE_SYNC||mc==MODE_SELF_TEST||mc==MODE_TRANSMIT_BIT||mc==MODE_TRANSMIT_VECTOR||mc==MODE_INHIBIT_TF||mc==MODE_OVERRIDE_TF) && transaction.rt_address!=TEST_RT_ADDRESS;
            const bool direct_data=quiet_mode || mc==MODE_SYNC_DATA;
            if(direct_data?mil1553_rx_data_bc_to_rt_available():mil1553_rx_data_rt_to_bc_available()){
                uint16_t word;bool parity_ok;
                data_diag_read(now_us);
                decode_rx_event(direct_data?mil1553_rx_get_data_bc_to_rt():mil1553_rx_get_data_rt_to_bc(),&word,&parity_ok);
                process_data(&transaction,&stats,word,parity_ok);
                if(transaction.data_count>transaction.word_count)transaction.valid=false;
            }
            if(mil1553_rx_cmd_status_available()){
                uint32_t event=mil1553_rx_get_cmd_status();
                if(mc==MODE_SYNC_DATA || quiet_mode){
                    if(!transaction.status_seen){
                        uint16_t word;bool parity_ok;
                        decode_rx_event(event,&word,&parity_ok);
                        process_status(&transaction,&stats,word,parity_ok);
                        if(transaction.rt_address!=TEST_RT_ADDRESS)transaction.valid=false;
                    }else{
                        if(mc==MODE_SYNC_DATA)mc17_extra_cs++;
                        else if(mc==MODE_SYNC)mc1_extra_cs++;
                        else if(mc==MODE_SELF_TEST)mc3_extra_cs++;
                        else if(mc==MODE_TRANSMIT_BIT)mc19_extra_cs++;
                        else if(mc==MODE_TRANSMIT_VECTOR)mc16_extra_cs++;
                        else if(mc==MODE_INHIBIT_TF||mc==MODE_OVERRIDE_TF)tf_stats[mc==MODE_OVERRIDE_TF].extra_cs++;
                        else mc8_extra_cs++;
                        transaction.valid=false;
                    }
                }else{
                    if(mc==MODE_RESET_RT)mc8_extra_cs++;
                    else if(mc==MODE_SYNC)mc1_extra_cs++;
                        else if(mc==MODE_SELF_TEST)mc3_extra_cs++;
                        else if(mc==MODE_TRANSMIT_BIT)mc19_extra_cs++;
                        else if(mc==MODE_TRANSMIT_VECTOR)mc16_extra_cs++;
                        else if(mc==MODE_INHIBIT_TF||mc==MODE_OVERRIDE_TF)tf_stats[mc==MODE_OVERRIDE_TF].extra_cs++;
                    else if(mc==MODE_TRANSMIT_LAST_COMMAND)mc18_extra_cs++;
                    else mc2_extra_cs++;
                    transaction.valid=false;
                }
            }
        }
        else if (state == BM_RT_TO_BC_DATA)
        {
            data_diag_poll(now_us);

            if (mil1553_rx_data_rt_to_bc_available())
            {
                data_diag_read(now_us);

                uint32_t event =
                    mil1553_rx_get_data_rt_to_bc();

                uint16_t word = 0u;

                bool parity_ok = false;

                decode_rx_event(
                    event,
                    &word,
                    &parity_ok
                );

                process_data(
                    &transaction,
                    &stats,
                    word,
                    parity_ok
                );

                last_word_us =
                    now_us;

                last_activity_us =
                    now_us;


                /* Ultimo DATA. */

                if (transaction.data_count >=
                    transaction.word_count)
                {
                    data_diag_snapshot();

                    finish_transaction(
                        &transaction,
                        &stats,
                        true
                    );

                    mil1553_rx_clear();

                    data_diag_clear_flags();

                    transaction_reset(
                        &transaction
                    );

                    state =
                        BM_WAIT_COMMAND;

                    last_word_us =
                        time_us_64();

                    last_activity_us =
                        last_word_us;
                }
            }
        }


        /* ====================================================
         * REFRESCAR TIEMPO
         * ====================================================
         *
         * Mantener el fix de timeout.
         * ====================================================
         */

        now_us =
            time_us_64();


        /* ====================================================
         * TIMEOUT
         * ====================================================
         */

        if ((state != BM_WAIT_COMMAND) &&
            ((now_us - last_word_us)
             >=
             BM_WORD_TIMEOUT_US))
        {
            /*
             * Capturar el estado del PIO ANTES de limpiarlo.
             */

            /* Al finalizar los DATA de un broadcast se espera la ventana
             * de silencio completa, sin tratarla como un timeout de protocolo. */
            const bool broadcast_complete =
                state == BM_BC_TO_RT_STATUS &&
                transaction.rt_address == BROADCAST_ADDRESS &&
                transaction.data_count == transaction.word_count &&
                !transaction.status_seen;
            const unsigned mc=BUS_1553_CMD_WC(transaction.command);
            const bool mode_silence=transaction.mode_status && (mc==MODE_RESET_RT||mc==MODE_SYNC||mc==MODE_SYNC_DATA||mc==MODE_SELF_TEST||mc==MODE_TRANSMIT_BIT||mc==MODE_TRANSMIT_VECTOR||mc==MODE_INHIBIT_TF||mc==MODE_OVERRIDE_TF) &&
                transaction.rt_address!=TEST_RT_ADDRESS;
            const bool mode_complete=state==BM_MODE_GUARD && (transaction.status_seen || mode_silence) && transaction.data_count>=transaction.word_count;
            if(mode_complete)data_diag_snapshot();
            if(!broadcast_complete && !mode_complete){
                data_diag_timeout(state);
                stats.timeout_errors++;
                stats.sequence_errors++;
            }

            /* finish_transaction clasifica el silencio esperado antes de marcar
             * el timeout como transaccion incompleta. Mantener contadores brutos. */
            /* Guardar transaccion invalida en RAM. */

            finish_transaction(
                &transaction,
                &stats,
                broadcast_complete || mode_complete
            );


            /* Recuperacion existente. */

            mil1553_rx_clear();

            data_diag_clear_flags();

            transaction_reset(
                &transaction
            );

            state =
                BM_WAIT_COMMAND;

            last_word_us =
                time_us_64();

            last_activity_us =
                last_word_us;
        }


        /* ====================================================
         * INFORME FINAL
         * ====================================================
         */

        if (test_started &&
            !report_done &&
            (state == BM_WAIT_COMMAND))
        {
            now_us =
                time_us_64();

            if ((now_us - last_activity_us)
                >=
                TEST_END_SILENCE_US)
            {
                report_done = true;

                if (min_edges == UINT32_MAX)
                {
                    min_edges = 0u;
                }


                /* ============================================
                 * INFORME GENERAL
                 * ============================================
                 */

                printf(
                    "\n\n"
                    "========================================\n"
                    "BM - RESULTADO DIAG STATUS 230 / MC16 SR / MC6 MC7 TF / MC3 MC19 BIT / MC1 MC17 SYNC / MC8 / MC18 / MC2 / BROADCAST\n"
                    "========================================\n\n"
                );

                printf(
                    "--- TRANSACCIONES ---\n"
                );

                printf(
                    "Iniciadas               : %lu\n",
                    (unsigned long)
                        stats.transactions_started
                );

                printf(
                    "Completas               : %lu\n",
                    (unsigned long)
                        stats.transactions_completed
                );

                printf(
                    "Validas                 : %lu\n",
                    (unsigned long)
                        stats.transactions_valid
                );

                printf(
                    "Invalidas               : %lu\n\n",
                    (unsigned long)
                        stats.transactions_invalid
                );


                /* ============================================
                 * DIRECCIONES
                 * ============================================
                 */

                printf(
                    "--- DIRECCIONES ---\n"
                );

                printf(
                    "BC -> RT iniciadas      : %lu\n",
                    (unsigned long)
                        stats.bc_to_rt_started
                );

                printf(
                    "BC -> RT validas        : %lu\n",
                    (unsigned long)
                        stats.bc_to_rt_valid
                );

                printf(
                    "RT -> BC iniciadas      : %lu\n",
                    (unsigned long)
                        stats.rt_to_bc_started
                );

                printf(
                    "RT -> BC validas        : %lu\n\n",
                    (unsigned long)
                        stats.rt_to_bc_valid
                );


                /* ============================================
                 * PALABRAS
                 * ============================================
                 */

                printf(
                    "--- PALABRAS ---\n"
                );

                printf(
                    "DATA recibidos          : %lu\n\n",
                    (unsigned long)
                        stats.data_words_received
                );


                /* ============================================
                 * STATUS
                 * ============================================
                 */

                printf(
                    "--- STATUS ---\n"
                );

                printf(
                    "Message Error           : %lu\n",
                    (unsigned long)
                        stats.status_message_error
                );

                printf(
                    "RT STATUS incorrecto    : %lu\n\n",
                    (unsigned long)
                        stats.status_rt_mismatch
                );


                /* ============================================
                 * ERRORES
                 * ============================================
                 */

                printf(
                    "--- ERRORES ---\n"
                );

                printf(
                    "COMMAND paridad         : %lu\n",
                    (unsigned long)
                        stats.command_parity_errors
                );

                printf(
                    "DATA paridad            : %lu\n",
                    (unsigned long)
                        stats.data_parity_errors
                );

                printf(
                    "STATUS paridad          : %lu\n",
                    (unsigned long)
                        stats.status_parity_errors
                );

                printf(
                    "Secuencia               : %lu\n",
                    (unsigned long)
                        stats.sequence_errors
                );

                printf(
                    "Timeout                 : %lu\n",
                    (unsigned long)
                        stats.timeout_errors
                );

                printf(
                    "Mode Code no soportado  : %lu\n\n",
                    (unsigned long)
                        stats.unsupported_mode_codes
                );


                /* ============================================
                 * DIAGNOSTICO FISICO BUS_PIN_P
                 * ============================================
                 */

                printf(
                    "--- DIAGNOSTICO FISICO GP%u / P ---\n", (unsigned)BUS_PIN_P
                );

                printf(
                    "Ventana por transaccion : %llu us\n",
                    (unsigned long long)
                        EDGE_MONITOR_WINDOW_US
                );

                printf(
                    "Transacciones con edges : %lu\n",
                    (unsigned long)
                        transactions_with_edges
                );

                printf(
                    "Transacciones sin edges : %lu\n",
                    (unsigned long)
                        transactions_without_edges
                );

                printf(
                    "Edges totales           : %lu\n",
                    (unsigned long)total_edges
                );

                printf(
                    "Edges minimos           : %lu\n",
                    (unsigned long)min_edges
                );

                printf(
                    "Edges maximos           : %lu\n",
                    (unsigned long)max_edges
                );

                printf(
                    "FIFO SM0 > 0 post ventana: %lu\n\n",
                    (unsigned long)
                        fifo_nonzero_after_window
                );


                /* ============================================
                 * DETALLE FISICO POR TRANSACCION
                 * ============================================
                 */

                printf("\n--- COBERTURA WC (OK / iniciadas) ---\nWC | BC->RT | RT->BC\n");
                for (unsigned i=0; i<32u; i++)
                    printf("%2u | %lu/%lu | %lu/%lu\n", i+1,
                        (unsigned long)test_wc_ok[0][i], (unsigned long)test_wc_started[0][i],
                        (unsigned long)test_wc_ok[1][i], (unsigned long)test_wc_started[1][i]);
                printf("DATA esperados (COMMAND capturados): %lu\n", (unsigned long)test_expected_words);
                printf("DATA compatibles (semilla: solo paridad): %lu\n", (unsigned long)test_correct_words);
                printf("DATA mismatch de patron: %lu\n\n", (unsigned long)test_pattern_errors);
                printf("\n--- RESULTADO ENSAYO BROADCAST ---\nRespuestas validas: %u/%u\nSilencios esperados OK: %u/%u\nResultados conformes: %u/%u\n",test_reply_ok,EXPECTED_REPLIES,test_silence_ok,EXPECTED_FOREIGN,test_passes,TEST_TRANSACTIONS);
                printf("Broadcast observados: %u/%u\nBroadcast validos sin STATUS: %u/%u\nBroadcast DATA observados: %u\nBroadcast STATUS inesperados: %u\n",broadcast_seen,EXPECTED_BROADCAST,broadcast_ok,EXPECTED_BROADCAST,broadcast_words,broadcast_status);
                printf("MC2 observados: %u/%u\nMC2 correctos: %u/%u\nMC2 BCR=0 correctos: %u\nMC2 BCR=1 correctos: %u\nMC2 STATUS faltantes: %u\nMC2 DATA inesperados: %u\nMC2 CMD/STATUS extra: %u\n",
                       mc2_seen,EXPECTED_MC2,mc2_ok,EXPECTED_MC2,mc2_bcr0,mc2_bcr1,mc2_missing,mc2_extra_data,mc2_extra_cs);
                printf("MC18 observados: %u/%u\nMC18 correctos: %u/%u\nMC18 BCR=0 correctos: %u\nMC18 BCR=1 correctos: %u\nMC18 DATA recibidos: %u\nMC18 STATUS faltantes: %u\nMC18 DATA faltantes: %u\nMC18 DATA inesperados: %u\nMC18 LAST mismatch: %u\nMC18 CMD/STATUS extra: %u\n",
                       mc18_seen,EXPECTED_MC18,mc18_ok,EXPECTED_MC18,mc18_bcr0,mc18_bcr1,mc18_data_words,mc18_missing,mc18_missing_data,mc18_extra_data,mc18_last_mismatch,mc18_extra_cs);
                printf("MC8 observados: %u/%u\nMC8 correctos: %u/%u\nMC8 individuales OK: %u/6\nMC8 broadcast OK: %u/5\nMC8 ajenos OK: %u/2\nMC8 STATUS faltantes: %u\nMC8 STATUS inesperados: %u\nMC8 DATA inesperados: %u\nMC8 CMD/STATUS extra: %u\n",
                       mc8_seen,EXPECTED_MC8,mc8_ok,EXPECTED_MC8,mc8_individual_ok,mc8_broadcast_ok,mc8_foreign_ok,
                       mc8_missing,mc8_unexpected_status,mc8_extra_data,mc8_extra_cs);
                printf("SYNC lecturas OK: %u/%u\n",probes_ok,EXPECTED_PROBES);
                printf("MC1 observados: %u/%u\nMC1 correctos: %u/%u\nMC1 individuales OK: %u/2\nMC1 broadcast OK: %u/2\nMC1 ajenos OK: %u/2\nMC1 STATUS faltantes: %u\nMC1 STATUS inesperados: %u\nMC1 DATA inesperados: %u\nMC1 CMD/STATUS extra: %u\n",
                       mc1_seen,EXPECTED_MC1,mc1_ok,EXPECTED_MC1,mc1_individual_ok,mc1_broadcast_ok,mc1_foreign_ok,
                       mc1_missing,mc1_unexpected_status,mc1_extra_data,mc1_extra_cs);
                printf("MC17 observados: %u/%u\nMC17 correctos: %u/%u\nMC17 individuales OK: %u/2\nMC17 broadcast OK: %u/2\nMC17 ajenos OK: %u/2\nMC17 STATUS faltantes: %u\nMC17 STATUS inesperados: %u\nMC17 CMD/STATUS extra: %u\nMC17 DATA observados: %u\nMC17 DATA faltantes: %u\nMC17 DATA inesperados: %u\nMC17 DATA incorrectos: %u\n",
                       mc17_seen,EXPECTED_MC17,mc17_ok,EXPECTED_MC17,mc17_individual_ok,mc17_broadcast_ok,mc17_foreign_ok,
                       mc17_missing,mc17_unexpected_status,mc17_extra_cs,mc17_words,mc17_missing_data,mc17_extra_data,mc17_wrong_data);
                printf("MC3 observados: %u/%u\nMC3 correctos: %u/%u\nMC3 individuales OK: %u/3\nMC3 broadcast OK: %u/2\nMC3 ajenos OK: %u/2\nMC3 STATUS faltantes: %u\nMC3 STATUS inesperados: %u\nMC3 DATA inesperados: %u\nMC3 CMD/STATUS extra: %u\n",
                       mc3_seen,EXPECTED_MC3,mc3_ok,EXPECTED_MC3,mc3_individual_ok,mc3_broadcast_ok,mc3_foreign_ok,mc3_missing,mc3_unexpected_status,mc3_extra_data,mc3_extra_cs);
                printf("MC16 observados: %u/%u\nMC16 correctos: %u/%u\nMC16 individuales OK: %u/15\nMC16 ajenos OK: %u/2\nMC16 STATUS faltantes: %u\nMC16 STATUS inesperados: %u\nMC16 DATA recibidos: %u\nMC16 DATA faltantes: %u\nMC16 DATA inesperados: %u\nMC16 VECTOR mismatch: %u\nMC16 CMD/STATUS extra: %u\n",
                       mc16_seen,EXPECTED_MC16,mc16_ok,EXPECTED_MC16,mc16_individual_ok,mc16_foreign_ok,mc16_missing,mc16_unexpected_status,mc16_words,mc16_missing_data,mc16_extra_data,mc16_wrong_bit,mc16_extra_cs);
                printf("MC19 observados: %u/%u\nMC19 correctos: %u/%u\nMC19 individuales OK: %u/15\nMC19 ajenos OK: %u/2\nMC19 STATUS faltantes: %u\nMC19 STATUS inesperados: %u\nMC19 DATA recibidos: %u\nMC19 DATA faltantes: %u\nMC19 DATA inesperados: %u\nMC19 BIT mismatch: %u\nMC19 CMD/STATUS extra: %u\n",
                       mc19_seen,EXPECTED_MC19,mc19_ok,EXPECTED_MC19,mc19_individual_ok,mc19_foreign_ok,mc19_missing,mc19_unexpected_status,mc19_words,mc19_missing_data,mc19_extra_data,mc19_wrong_bit,mc19_extra_cs);
                for(unsigned i=0;i<saved_count;i++){
                    const mil1553_transaction_t *t=&saved_diag[i].transaction;
                    if(!t->mode_status){
                        uint16_t expected_probe[3];
                        if(sync_probe_expected(t->index,expected_probe))
                            printf("SYNC PROBE TX %lu | REF=0x%04X | GEN=%u | MC=%u | %s\n",
                                   (unsigned long)t->index,(unsigned)t->data[0],(unsigned)t->data[1],(unsigned)t->data[2],
                                   test_verdict[t->index-1u]?"OK":"BAD");
                        continue;
                    }
                    bool pass=t->index>=1u && t->index<=TEST_TRANSACTIONS && test_verdict[t->index-1u];
                    if(BUS_1553_CMD_WC(t->command)==MODE_TRANSMIT_LAST_COMMAND)
                        printf("MC18 TX %lu | SA=%u | CMD=0x%04X | STATUS=0x%04X | BCR=%u | DATA=%u | LAST=0x%04X | %s\n",
                               (unsigned long)t->index,(unsigned)t->subaddress,(unsigned)t->command,(unsigned)t->status,
                               (t->status&STATUS_BCR_MASK)?1u:0u,(unsigned)t->data_count,(unsigned)t->data[0],pass?"OK":"BAD");
                    else if(BUS_1553_CMD_WC(t->command)==MODE_SYNC_DATA)
                    printf("MC17 TX %lu | SA=%u | CMD=0x%04X | STATUS=0x%04X | BCR=%u | DATA=%u | VALUE=0x%04X | %s\n",
                           (unsigned long)t->index,(unsigned)t->subaddress,(unsigned)t->command,(unsigned)t->status,
                           (t->status&STATUS_BCR_MASK)?1u:0u,(unsigned)t->data_count,(unsigned)t->data[0],pass?"OK":"BAD");
                    else if(BUS_1553_CMD_WC(t->command)==MODE_TRANSMIT_VECTOR)
                        printf("MC16 TX %lu | SA=%u | CMD=0x%04X | STATUS=0x%04X | BCR=%u | DATA=%u | VECTOR=0x%04X | %s\n",
                               (unsigned long)t->index,(unsigned)t->subaddress,(unsigned)t->command,(unsigned)t->status,
                               (t->status&STATUS_BCR_MASK)?1u:0u,(unsigned)t->data_count,(unsigned)t->data[0],pass?"OK":"BAD");
                    else if(BUS_1553_CMD_WC(t->command)==MODE_TRANSMIT_BIT)
                        printf("MC19 TX %lu | SA=%u | CMD=0x%04X | STATUS=0x%04X | BCR=%u | DATA=%u | BIT=0x%04X | %s\n",
                               (unsigned long)t->index,(unsigned)t->subaddress,(unsigned)t->command,(unsigned)t->status,
                               (t->status&STATUS_BCR_MASK)?1u:0u,(unsigned)t->data_count,(unsigned)t->data[0],pass?"OK":"BAD");
                    else if(BUS_1553_CMD_WC(t->command)==MODE_RESET_RT || BUS_1553_CMD_WC(t->command)==MODE_SYNC || BUS_1553_CMD_WC(t->command)==MODE_SELF_TEST || BUS_1553_CMD_WC(t->command)==MODE_INHIBIT_TF || BUS_1553_CMD_WC(t->command)==MODE_OVERRIDE_TF)
                    printf("MC%u TX %lu | SA=%u | CMD=0x%04X | STATUS=0x%04X | BCR=%u | DATA=%u | %s\n",
                           (unsigned)BUS_1553_CMD_WC(t->command),(unsigned long)t->index,(unsigned)t->subaddress,(unsigned)t->command,(unsigned)t->status,
                           (t->status&STATUS_BCR_MASK)?1u:0u,(unsigned)t->data_count,pass?"OK":"BAD");
                    else
                    printf("MC2 TX %lu | SA=%u | CMD=0x%04X | STATUS=0x%04X | BCR=%u | DATA=%u | %s\n",
                           (unsigned long)t->index,(unsigned)t->subaddress,(unsigned)t->command,(unsigned)t->status,
                           (t->status&STATUS_BCR_MASK)?1u:0u,(unsigned)t->data_count,pass?"OK":"BAD");
                }
                printf("MC6 observados: %u/%u\nMC6 correctos: %u/%u\nMC6 individuales OK: %u/5\nMC6 broadcast OK: %u/2\nMC6 ajenos OK: %u/1\nMC6 STATUS faltantes: %u\nMC6 STATUS inesperados: %u\nMC6 DATA inesperados: %u\nMC6 CMD/STATUS extra: %u\n",
                       tf_stats[0].seen,EXPECTED_MC6,tf_stats[0].ok,EXPECTED_MC6,tf_stats[0].individual_ok,tf_stats[0].broadcast_ok,tf_stats[0].foreign_ok,
                       tf_stats[0].missing,tf_stats[0].unexpected_status,tf_stats[0].extra_data,tf_stats[0].extra_cs);
                printf("MC7 observados: %u/%u\nMC7 correctos: %u/%u\nMC7 individuales OK: %u/5\nMC7 broadcast OK: %u/2\nMC7 ajenos OK: %u/2\nMC7 STATUS faltantes: %u\nMC7 STATUS inesperados: %u\nMC7 DATA inesperados: %u\nMC7 CMD/STATUS extra: %u\n",
                       tf_stats[1].seen,EXPECTED_MC7,tf_stats[1].ok,EXPECTED_MC7,tf_stats[1].individual_ok,tf_stats[1].broadcast_ok,tf_stats[1].foreign_ok,
                       tf_stats[1].missing,tf_stats[1].unexpected_status,tf_stats[1].extra_data,tf_stats[1].extra_cs);
                for(unsigned i=0;i<TEST_TRANSACTIONS;i++)
                    printf("ENSAYO TX %u: %s\n",i+1u,test_verdict[i]?"OK":"BAD");
                signature_print();
                for(unsigned i=0;i<96u;i++)
                    printf("DIAG BM TX %u | EARLY_APPLIED=%u\n",350u+2u*i,diag_early_applied[i]?1u:0u);

                printf(
                    "--- DETALLE POR TRANSACCION ---\n"
                );

                printf(
                    "TX  PCpre PCpost Pinicial Edges "
                    "Pfinal PCfin FIFO\n"
                );

                printf(
                    "----------------------------------------"
                    "----------------\n"
                );

                for (uint32_t i = 0u;
                     i < TEST_TRANSACTIONS;
                     i++)
                {
                    printf(
                        "%2lu    %2u     %2u      %u     %4lu"
                        "     %u     %2u    %u\n",
                        (unsigned long)(i + 1u),
                        edge_diag[i].pc_before_rearm,
                        edge_diag[i].pc_after_rearm,
                        edge_diag[i].initial_level,
                        (unsigned long)edge_diag[i].edges,
                        edge_diag[i].final_level,
                        edge_diag[i].pc_after_window,
                        edge_diag[i].fifo_after_window
                    );
                }


                /* ============================================
                 * RESUMEN DIAGNOSTICO DATA
                 * ============================================
                 */

                printf(
                    "\n"
                    "--- RESUMEN DIAGNOSTICO DATA ---\n"
                );

                printf(
                    "TX con RXSTALL fase DATA : %lu\n",
                    (unsigned long)
                        diag_stall_transactions
                );

                printf(
                    "FIFO maxima observada    : %u / 8\n",
                    diag_max_fifo
                );

                printf(
                    "Max intervalo polling    : %lu us\n",
                    (unsigned long)
                        diag_max_poll_gap_us
                );

                printf(
                    "Max intervalo lecturas   : %lu us\n",
                    (unsigned long)
                        diag_max_read_gap_us
                );

                printf(
                    "Registros guardados      : %lu / %u\n",
                    (unsigned long)saved_count,
                    BM_DIAG_MAX_SAVED
                );

                printf(
                    "Registros no guardados   : %lu\n",
                    (unsigned long)saved_dropped
                );


                /* ============================================
                 * MOSTRAR REGISTROS GUARDADOS
                 * ============================================
                 */

                for (uint32_t i = 0u;
                     i < saved_count;
                     i++)
                {
                    print_transaction(
                        &saved_diag[i].transaction,
                        saved_diag[i].complete
                    );

                    print_data_diag(
                        &saved_diag[i]
                    );
                }


                /* ============================================
                 * TASAS
                 * ============================================
                 */

                printf(
                    "\n"
                    "--- TASAS ---\n"
                );

                print_rate(
                    "Transacciones validas",
                    stats.transactions_valid,
                    TEST_TRANSACTIONS
                );

                print_rate(
                    "Transacciones completas",
                    stats.transactions_completed,
                    TEST_TRANSACTIONS
                );

                print_rejects();
                printf(
                    "\n"
                    "========================================\n"
                    "FIN DEL INFORME BM\n"
                    "========================================\n"
                );
            }
        }

        tight_loop_contents();
    }
}