#include <stdio.h>
#include <stdint.h>
#include <stdbool.h>
#include "pico/stdlib.h"
#include "hardware/clocks.h"
#include "hardware/pio.h"
#include "hardware/regs/pio.h"
#include "bus/bus.h"
#include "bus/mil1553_tx.h"
#include "bus/mil1553_rx.h"

#define TEST_TRANSACTIONS 540u
_Static_assert(TEST_TRANSACTIONS == 540u, "fixed 540-command test schedule");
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



#define MAX_WC 32u
#define INTER_TRANSACTION_MS 100u
#define RESPONSE_TIMEOUT_US 1500ull
#define RXSTALL_MASK (1u << (PIO_FDEBUG_RXSTALL_LSB + 1u))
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
static void prepare_test_patterns(void)
{
    for (unsigned tr=0; tr<2u; tr++)
        for (unsigned wc=1; wc<=MAX_WC; wc++)
            for (unsigned i=0; i<wc; i++)
                test_patterns[tr][wc-1u][i] = position_mask(tr,wc,i);
}

static void decode(uint32_t e,uint16_t *w,bool *p){
    uint32_t a=e&MIL1553_RX_PAYLOAD_MASK;
    *w=(uint16_t)((a>>MIL1553_RX_WORD_SHIFT)&MIL1553_RX_WORD_MASK);
    *p=(a&MIL1553_RX_PARITY_MASK)==bus_compute_odd_parity(*w);
}
static const char *direction(unsigned tr){return tr?"RT -> BC":"BC -> RT";}

/* Mode codes 2, 8 y 18: STATUS (salvo MC8 broadcast/ajeno), DATA solo MC18.
 * Usar la misma ruta RX que una consulta individual RT->BC, pero
 * sin indexar las tablas WC ni incrementar las firmas de DATA.
 * Se conserva toda la ventana RX para descubrir DATA inesperados. */
typedef struct {
    uint32_t started,ok,bcr0,bcr1,missing,unexpected_data,unexpected_cs,parity_errors,missing_data,data_mismatch,words;
    uint32_t unexpected_status,individual_ok,broadcast_ok,foreign_ok;
} mode_stats_t;

static bool run_mode(unsigned tx, const test_case_t *c, mode_stats_t *m)
{
    uint16_t command=scheduled_command(tx);
    uint16_t expected=BUS_1553_STATUS_MAKE(c->rt,false) | (c->bcr?STATUS_BCR_MASK:0u) | c->flags;
    const bool is18=c->field==MODE_TRANSMIT_LAST_COMMAND;
    const bool is8=c->field==MODE_RESET_RT;
    const bool is1=c->field==MODE_SYNC;
    const bool is3=c->field==MODE_SELF_TEST;
    const bool is19=c->field==MODE_TRANSMIT_BIT;
    const bool is16=c->field==MODE_TRANSMIT_VECTOR;
    const bool is_tf=c->field==MODE_INHIBIT_TF || c->field==MODE_OVERRIDE_TF;
    const bool expect_status=!(is8||is1||is3||is19||is16||is_tf) || c->rt==TEST_RT_ADDRESS;
    const unsigned expected_words=(is18||((is19||is16)&&expect_status))?1u:0u;
    uint16_t status=0,last=0;
    bool data_parity=true,data_before_status=false;
    bool echo_seen=false,echo_valid=false,status_seen=false,status_parity=false;
    unsigned data_count=0,extra_cs=0;
    m->started++;
    mil1553_rx_clear();pio1->fdebug=RXSTALL_MASK;
    uint64_t start_us=time_us_64();
    mil1553_tx_send_word(BUS_1553_SYNC_CMD_STATUS,command);
    while(time_us_64()-start_us<RESPONSE_TIMEOUT_US){
        if(mil1553_rx_cmd_status_available()){
            uint16_t w;bool p;decode(mil1553_rx_get_cmd_status(),&w,&p);
            if(!echo_seen && !status_seen && w==command){
                echo_seen=true;echo_valid=p;
            }else if(!status_seen){
                status_seen=true;status=w;status_parity=p;
            }else extra_cs++;
        }
        if(mil1553_rx_data_available()){
            uint16_t word;bool p;decode(mil1553_rx_get_data(),&word,&p);
            if(!status_seen)data_before_status=true;
            if(data_count==0u)last=word;
            if(!p){data_parity=false;m->parity_errors++;}
            data_count++;
        }
        tight_loop_contents();
    }
    bool stalled=(pio1->fdebug&RXSTALL_MASK)!=0u;
    bool status_ok=expect_status?(status_seen && status_parity && status==expected):!status_seen;
    bool pass=echo_valid && status_ok && data_count==expected_words &&
              !data_before_status && data_parity && (!expected_words || last==c->last) && extra_cs==0u && !stalled;
    if(pass){
        m->ok++;
        if(status&STATUS_BCR_MASK)m->bcr1++;else m->bcr0++;
        if(is8||is1||is3||is19||is16||is_tf){
            if(expect_status)m->individual_ok++;
            else if(c->rt==BROADCAST_ADDRESS)m->broadcast_ok++;
            else m->foreign_ok++;
        }
    }
    if(expect_status && !status_seen)m->missing++;
    if(!expect_status && status_seen)m->unexpected_status++;
    if(status_seen && !status_parity)m->parity_errors++;
    if(echo_seen && !echo_valid)m->parity_errors++;
    m->words+=data_count;
    if(data_count<expected_words)m->missing_data+=expected_words-data_count;
    if(data_count>expected_words)m->unexpected_data+=data_count-expected_words;
    if((is18||is19||is16) && data_count && last!=c->last)m->data_mismatch++;
    m->unexpected_cs+=extra_cs;
    if(is18){
        printf("MC18 TX %u | SA=%u | CMD=0x%04X | STATUS=0x%04X | BCR=%u | DATA=%u | LAST=0x%04X | %s\n",
               tx,c->sa,(unsigned)command,(unsigned)status,(status&STATUS_BCR_MASK)?1u:0u,data_count,(unsigned)last,pass?"OK":"BAD");
        printf("MC18 esperado=0x%04X | LAST esperado=0x%04X | echo=%s | STATUS recibido=%s | paridad STATUS/DATA=%s/%s | RXSTALL=%s | extra CMD/STATUS=%u\n",
               (unsigned)expected,(unsigned)c->last,echo_valid?"OK":"ERROR",status_seen?"SI":"NO",
               status_parity?"OK":"ERROR",data_parity?"OK":"ERROR",stalled?"SI":"NO",extra_cs);
    }else if(is16){
        printf("MC16 TX %u | SA=%u | CMD=0x%04X | STATUS=0x%04X | BCR=%u | DATA=%u | VECTOR=0x%04X | %s\n",
               tx,c->sa,(unsigned)command,(unsigned)status,(status&STATUS_BCR_MASK)?1u:0u,data_count,(unsigned)last,pass?"OK":"BAD");
    }else if(is19){
        printf("MC19 TX %u | SA=%u | CMD=0x%04X | STATUS=0x%04X | BCR=%u | DATA=%u | BIT=0x%04X | %s\n",
               tx,c->sa,(unsigned)command,(unsigned)status,(status&STATUS_BCR_MASK)?1u:0u,data_count,(unsigned)last,pass?"OK":"BAD");
    }else if(is8||is1||is3||is_tf){
        printf("MC%u TX %u | SA=%u | CMD=0x%04X | STATUS=0x%04X | BCR=%u | DATA=%u | %s\n",
               c->field,tx,c->sa,(unsigned)command,(unsigned)status,(status&STATUS_BCR_MASK)?1u:0u,data_count,pass?"OK":"BAD");
        printf("MC%u tipo=%s | STATUS recibido=%s | echo=%s | RXSTALL=%s | extra CMD/STATUS=%u\n",
               c->field,expect_status?"INDIVIDUAL":(c->rt==BROADCAST_ADDRESS?"BROADCAST":"AJENO"),
               status_seen?"SI":"NO",echo_valid?"OK":"ERROR",stalled?"SI":"NO",extra_cs);
    }else{
    printf("MC2 TX %u | SA=%u | CMD=0x%04X | STATUS=0x%04X | BCR=%u | DATA=%u | %s\n",
           tx,c->sa,(unsigned)command,(unsigned)status,(status&STATUS_BCR_MASK)?1u:0u,data_count,pass?"OK":"BAD");
    printf("MC2 esperado=0x%04X | echo=%s | STATUS recibido=%s | paridad=%s | RXSTALL=%s | extra CMD/STATUS=%u\n",
           (unsigned)expected,echo_valid?"OK":"ERROR",status_seen?"SI":"NO",
           status_parity?"OK":"ERROR",stalled?"SI":"NO",extra_cs);
    }
    return pass;
}
/* MC17: COMMAND y una DATA del BC sin gap, luego STATUS individual.
 * La DATA enviada se valida por BM (no tomar el eco local por respuesta).
 * Conservamos toda la ventana de STATUS para detectar respuestas extra. */
static bool run_sync17(unsigned tx,const test_case_t *c,mode_stats_t *m)
{
    const bool expect_status=c->rt==TEST_RT_ADDRESS;
    uint16_t command=scheduled_command(tx),status=0u;
    bool status_seen=false,status_parity=false;
    unsigned extra_cs=0u;
    m->started++;
    mil1553_rx_clear();pio1->fdebug=RXSTALL_MASK;
    mil1553_tx_send_word(BUS_1553_SYNC_CMD_STATUS,command);
    mil1553_tx_send_word(BUS_1553_SYNC_DATA,c->last);
    m->words++;
    mil1553_tx_wait_idle();
    mil1553_rx_cmd_status_rearm();
    uint64_t start=time_us_64();
    while(time_us_64()-start<RESPONSE_TIMEOUT_US){
        if(mil1553_rx_cmd_status_available()){
            uint16_t w;bool p;decode(mil1553_rx_get_cmd_status(),&w,&p);
            if(!status_seen){status_seen=true;status=w;status_parity=p;}
            else extra_cs++;
        }
        tight_loop_contents();
    }
    const bool pass=(expect_status?(status_seen && status_parity && status==(BUS_1553_STATUS_MAKE(c->rt,false)|c->flags)):!status_seen)
        && extra_cs==0u;
    if(pass){
        m->ok++;
        if(expect_status)m->individual_ok++;
        else if(c->rt==BROADCAST_ADDRESS)m->broadcast_ok++;
        else m->foreign_ok++;
    }
    if(expect_status && !status_seen)m->missing++;
    if(!expect_status && status_seen)m->unexpected_status++;
    if(status_seen && !status_parity)m->parity_errors++;
    m->unexpected_cs+=extra_cs;
    printf("MC17 TX %u | SA=%u | CMD=0x%04X | STATUS=0x%04X | BCR=%u | DATA=1 | VALUE=0x%04X | %s\n",
        tx,c->sa,(unsigned)command,(unsigned)status,(status&STATUS_BCR_MASK)?1u:0u,(unsigned)c->last,pass?"OK":"BAD");
    return pass;
}
/* Arranque por USB: no habilitar el PIO antes de alimentar las tres Pico.
 * La PC envia I para inicializar. Solo BC espera S para arrancar el ensayo.
 * Sin comandos por el USB no hay trafico de prueba.
 * Se conservan las primeras 189 y se agregan 42 para MC1/MC17. */

/* Solo banco de pruebas: no enviar estos comandos en un bus operativo. */
typedef struct {uint16_t cmd;uint8_t n_tx;uint16_t tx_data;uint8_t n_status;uint16_t status;uint8_t n_rx;uint16_t rx_data;} reject_case_t;
static const reject_case_t reject_cases[]={
    {0x3FE9u,0u,0x0000u,1u,0x3C00u,0u,0x0000u}, /* RESERVADO_9 */
    {0x3FF2u,0u,0x0000u,1u,0x3C00u,1u,0x3FE9u}, /* LEER_LAST */
    {0x3C02u,0u,0x0000u,1u,0x3C00u,0u,0x0000u}, /* LEER_STATUS */
    {0x3FF0u,0u,0x0000u,1u,0x3800u,1u,0x0000u}, /* RECUPERACION */
    {0x3C0Au,0u,0x0000u,1u,0x3C00u,0u,0x0000u}, /* RESERVADO_10 */
    {0x3FF2u,0u,0x0000u,1u,0x3C00u,1u,0x3C0Au}, /* LEER_LAST */
    {0x3C02u,0u,0x0000u,1u,0x3C00u,0u,0x0000u}, /* LEER_STATUS */
    {0x3FF0u,0u,0x0000u,1u,0x3800u,1u,0x0000u}, /* RECUPERACION */
    {0x3FEBu,0u,0x0000u,1u,0x3C00u,0u,0x0000u}, /* RESERVADO_11 */
    {0x3FF2u,0u,0x0000u,1u,0x3C00u,1u,0x3FEBu}, /* LEER_LAST */
    {0x3C02u,0u,0x0000u,1u,0x3C00u,0u,0x0000u}, /* LEER_STATUS */
    {0x3FF0u,0u,0x0000u,1u,0x3800u,1u,0x0000u}, /* RECUPERACION */
    {0x3C0Cu,0u,0x0000u,1u,0x3C00u,0u,0x0000u}, /* RESERVADO_12 */
    {0x3FF2u,0u,0x0000u,1u,0x3C00u,1u,0x3C0Cu}, /* LEER_LAST */
    {0x3C02u,0u,0x0000u,1u,0x3C00u,0u,0x0000u}, /* LEER_STATUS */
    {0x3FF0u,0u,0x0000u,1u,0x3800u,1u,0x0000u}, /* RECUPERACION */
    {0x3FEDu,0u,0x0000u,1u,0x3C00u,0u,0x0000u}, /* RESERVADO_13 */
    {0x3FF2u,0u,0x0000u,1u,0x3C00u,1u,0x3FEDu}, /* LEER_LAST */
    {0x3C02u,0u,0x0000u,1u,0x3C00u,0u,0x0000u}, /* LEER_STATUS */
    {0x3FF0u,0u,0x0000u,1u,0x3800u,1u,0x0000u}, /* RECUPERACION */
    {0x3C0Eu,0u,0x0000u,1u,0x3C00u,0u,0x0000u}, /* RESERVADO_14 */
    {0x3FF2u,0u,0x0000u,1u,0x3C00u,1u,0x3C0Eu}, /* LEER_LAST */
    {0x3C02u,0u,0x0000u,1u,0x3C00u,0u,0x0000u}, /* LEER_STATUS */
    {0x3FF0u,0u,0x0000u,1u,0x3800u,1u,0x0000u}, /* RECUPERACION */
    {0x3FEFu,0u,0x0000u,1u,0x3C00u,0u,0x0000u}, /* RESERVADO_15 */
    {0x3FF2u,0u,0x0000u,1u,0x3C00u,1u,0x3FEFu}, /* LEER_LAST */
    {0x3C02u,0u,0x0000u,1u,0x3C00u,0u,0x0000u}, /* LEER_STATUS */
    {0x3FF0u,0u,0x0000u,1u,0x3800u,1u,0x0000u}, /* RECUPERACION */
    {0x3C16u,0u,0x0000u,1u,0x3C00u,0u,0x0000u}, /* RESERVADO_TX_22 */
    {0x3FF2u,0u,0x0000u,1u,0x3C00u,1u,0x3C16u}, /* LEER_LAST */
    {0x3C02u,0u,0x0000u,1u,0x3C00u,0u,0x0000u}, /* LEER_STATUS */
    {0x3FF0u,0u,0x0000u,1u,0x3800u,1u,0x0000u}, /* RECUPERACION */
    {0x3BF6u,1u,0xA516u,1u,0x3C00u,0u,0x0000u}, /* RESERVADO_RX_22 */
    {0x3FF2u,0u,0x0000u,1u,0x3C00u,1u,0x3BF6u}, /* LEER_LAST */
    {0x3C02u,0u,0x0000u,1u,0x3C00u,0u,0x0000u}, /* LEER_STATUS */
    {0x3FF0u,0u,0x0000u,1u,0x3800u,1u,0x0000u}, /* RECUPERACION */
    {0x3FF7u,0u,0x0000u,1u,0x3C00u,0u,0x0000u}, /* RESERVADO_TX_23 */
    {0x3FF2u,0u,0x0000u,1u,0x3C00u,1u,0x3FF7u}, /* LEER_LAST */
    {0x3C02u,0u,0x0000u,1u,0x3C00u,0u,0x0000u}, /* LEER_STATUS */
    {0x3FF0u,0u,0x0000u,1u,0x3800u,1u,0x0000u}, /* RECUPERACION */
    {0x3817u,1u,0xA517u,1u,0x3C00u,0u,0x0000u}, /* RESERVADO_RX_23 */
    {0x3FF2u,0u,0x0000u,1u,0x3C00u,1u,0x3817u}, /* LEER_LAST */
    {0x3C02u,0u,0x0000u,1u,0x3C00u,0u,0x0000u}, /* LEER_STATUS */
    {0x3FF0u,0u,0x0000u,1u,0x3800u,1u,0x0000u}, /* RECUPERACION */
    {0x3C18u,0u,0x0000u,1u,0x3C00u,0u,0x0000u}, /* RESERVADO_TX_24 */
    {0x3FF2u,0u,0x0000u,1u,0x3C00u,1u,0x3C18u}, /* LEER_LAST */
    {0x3C02u,0u,0x0000u,1u,0x3C00u,0u,0x0000u}, /* LEER_STATUS */
    {0x3FF0u,0u,0x0000u,1u,0x3800u,1u,0x0000u}, /* RECUPERACION */
    {0x3BF8u,1u,0xA518u,1u,0x3C00u,0u,0x0000u}, /* RESERVADO_RX_24 */
    {0x3FF2u,0u,0x0000u,1u,0x3C00u,1u,0x3BF8u}, /* LEER_LAST */
    {0x3C02u,0u,0x0000u,1u,0x3C00u,0u,0x0000u}, /* LEER_STATUS */
    {0x3FF0u,0u,0x0000u,1u,0x3800u,1u,0x0000u}, /* RECUPERACION */
    {0x3FF9u,0u,0x0000u,1u,0x3C00u,0u,0x0000u}, /* RESERVADO_TX_25 */
    {0x3FF2u,0u,0x0000u,1u,0x3C00u,1u,0x3FF9u}, /* LEER_LAST */
    {0x3C02u,0u,0x0000u,1u,0x3C00u,0u,0x0000u}, /* LEER_STATUS */
    {0x3FF0u,0u,0x0000u,1u,0x3800u,1u,0x0000u}, /* RECUPERACION */
    {0x3819u,1u,0xA519u,1u,0x3C00u,0u,0x0000u}, /* RESERVADO_RX_25 */
    {0x3FF2u,0u,0x0000u,1u,0x3C00u,1u,0x3819u}, /* LEER_LAST */
    {0x3C02u,0u,0x0000u,1u,0x3C00u,0u,0x0000u}, /* LEER_STATUS */
    {0x3FF0u,0u,0x0000u,1u,0x3800u,1u,0x0000u}, /* RECUPERACION */
    {0x3C1Au,0u,0x0000u,1u,0x3C00u,0u,0x0000u}, /* RESERVADO_TX_26 */
    {0x3FF2u,0u,0x0000u,1u,0x3C00u,1u,0x3C1Au}, /* LEER_LAST */
    {0x3C02u,0u,0x0000u,1u,0x3C00u,0u,0x0000u}, /* LEER_STATUS */
    {0x3FF0u,0u,0x0000u,1u,0x3800u,1u,0x0000u}, /* RECUPERACION */
    {0x3BFAu,1u,0xA51Au,1u,0x3C00u,0u,0x0000u}, /* RESERVADO_RX_26 */
    {0x3FF2u,0u,0x0000u,1u,0x3C00u,1u,0x3BFAu}, /* LEER_LAST */
    {0x3C02u,0u,0x0000u,1u,0x3C00u,0u,0x0000u}, /* LEER_STATUS */
    {0x3FF0u,0u,0x0000u,1u,0x3800u,1u,0x0000u}, /* RECUPERACION */
    {0x3FFBu,0u,0x0000u,1u,0x3C00u,0u,0x0000u}, /* RESERVADO_TX_27 */
    {0x3FF2u,0u,0x0000u,1u,0x3C00u,1u,0x3FFBu}, /* LEER_LAST */
    {0x3C02u,0u,0x0000u,1u,0x3C00u,0u,0x0000u}, /* LEER_STATUS */
    {0x3FF0u,0u,0x0000u,1u,0x3800u,1u,0x0000u}, /* RECUPERACION */
    {0x381Bu,1u,0xA51Bu,1u,0x3C00u,0u,0x0000u}, /* RESERVADO_RX_27 */
    {0x3FF2u,0u,0x0000u,1u,0x3C00u,1u,0x381Bu}, /* LEER_LAST */
    {0x3C02u,0u,0x0000u,1u,0x3C00u,0u,0x0000u}, /* LEER_STATUS */
    {0x3FF0u,0u,0x0000u,1u,0x3800u,1u,0x0000u}, /* RECUPERACION */
    {0x3C1Cu,0u,0x0000u,1u,0x3C00u,0u,0x0000u}, /* RESERVADO_TX_28 */
    {0x3FF2u,0u,0x0000u,1u,0x3C00u,1u,0x3C1Cu}, /* LEER_LAST */
    {0x3C02u,0u,0x0000u,1u,0x3C00u,0u,0x0000u}, /* LEER_STATUS */
    {0x3FF0u,0u,0x0000u,1u,0x3800u,1u,0x0000u}, /* RECUPERACION */
    {0x3BFCu,1u,0xA51Cu,1u,0x3C00u,0u,0x0000u}, /* RESERVADO_RX_28 */
    {0x3FF2u,0u,0x0000u,1u,0x3C00u,1u,0x3BFCu}, /* LEER_LAST */
    {0x3C02u,0u,0x0000u,1u,0x3C00u,0u,0x0000u}, /* LEER_STATUS */
    {0x3FF0u,0u,0x0000u,1u,0x3800u,1u,0x0000u}, /* RECUPERACION */
    {0x3FFDu,0u,0x0000u,1u,0x3C00u,0u,0x0000u}, /* RESERVADO_TX_29 */
    {0x3FF2u,0u,0x0000u,1u,0x3C00u,1u,0x3FFDu}, /* LEER_LAST */
    {0x3C02u,0u,0x0000u,1u,0x3C00u,0u,0x0000u}, /* LEER_STATUS */
    {0x3FF0u,0u,0x0000u,1u,0x3800u,1u,0x0000u}, /* RECUPERACION */
    {0x381Du,1u,0xA51Du,1u,0x3C00u,0u,0x0000u}, /* RESERVADO_RX_29 */
    {0x3FF2u,0u,0x0000u,1u,0x3C00u,1u,0x381Du}, /* LEER_LAST */
    {0x3C02u,0u,0x0000u,1u,0x3C00u,0u,0x0000u}, /* LEER_STATUS */
    {0x3FF0u,0u,0x0000u,1u,0x3800u,1u,0x0000u}, /* RECUPERACION */
    {0x3C1Eu,0u,0x0000u,1u,0x3C00u,0u,0x0000u}, /* RESERVADO_TX_30 */
    {0x3FF2u,0u,0x0000u,1u,0x3C00u,1u,0x3C1Eu}, /* LEER_LAST */
    {0x3C02u,0u,0x0000u,1u,0x3C00u,0u,0x0000u}, /* LEER_STATUS */
    {0x3FF0u,0u,0x0000u,1u,0x3800u,1u,0x0000u}, /* RECUPERACION */
    {0x3BFEu,1u,0xA51Eu,1u,0x3C00u,0u,0x0000u}, /* RESERVADO_RX_30 */
    {0x3FF2u,0u,0x0000u,1u,0x3C00u,1u,0x3BFEu}, /* LEER_LAST */
    {0x3C02u,0u,0x0000u,1u,0x3C00u,0u,0x0000u}, /* LEER_STATUS */
    {0x3FF0u,0u,0x0000u,1u,0x3800u,1u,0x0000u}, /* RECUPERACION */
    {0x3FFFu,0u,0x0000u,1u,0x3C00u,0u,0x0000u}, /* RESERVADO_TX_31 */
    {0x3FF2u,0u,0x0000u,1u,0x3C00u,1u,0x3FFFu}, /* LEER_LAST */
    {0x3C02u,0u,0x0000u,1u,0x3C00u,0u,0x0000u}, /* LEER_STATUS */
    {0x3FF0u,0u,0x0000u,1u,0x3800u,1u,0x0000u}, /* RECUPERACION */
    {0x381Fu,1u,0xA51Fu,1u,0x3C00u,0u,0x0000u}, /* RESERVADO_RX_31 */
    {0x3FF2u,0u,0x0000u,1u,0x3C00u,1u,0x381Fu}, /* LEER_LAST */
    {0x3C02u,0u,0x0000u,1u,0x3C00u,0u,0x0000u}, /* LEER_STATUS */
    {0x3FF0u,0u,0x0000u,1u,0x3800u,1u,0x0000u}, /* RECUPERACION */
    {0x3C00u,0u,0x0000u,1u,0x3C00u,0u,0x0000u}, /* NO_IMPLEMENTADO_0 */
    {0x3FF2u,0u,0x0000u,1u,0x3C00u,1u,0x3C00u}, /* LEER_LAST */
    {0x3C02u,0u,0x0000u,1u,0x3C00u,0u,0x0000u}, /* LEER_STATUS */
    {0x3FF0u,0u,0x0000u,1u,0x3800u,1u,0x0000u}, /* RECUPERACION */
    {0x3C04u,0u,0x0000u,1u,0x3C00u,0u,0x0000u}, /* NO_IMPLEMENTADO_4 */
    {0x3FF2u,0u,0x0000u,1u,0x3C00u,1u,0x3C04u}, /* LEER_LAST */
    {0x3C02u,0u,0x0000u,1u,0x3C00u,0u,0x0000u}, /* LEER_STATUS */
    {0x3FF0u,0u,0x0000u,1u,0x3800u,1u,0x0000u}, /* RECUPERACION */
    {0x3C05u,0u,0x0000u,1u,0x3C00u,0u,0x0000u}, /* NO_IMPLEMENTADO_5 */
    {0x3FF2u,0u,0x0000u,1u,0x3C00u,1u,0x3C05u}, /* LEER_LAST */
    {0x3C02u,0u,0x0000u,1u,0x3C00u,0u,0x0000u}, /* LEER_STATUS */
    {0x3FF0u,0u,0x0000u,1u,0x3800u,1u,0x0000u}, /* RECUPERACION */
    {0x3BF4u,1u,0x0001u,1u,0x3C00u,0u,0x0000u}, /* NO_IMPLEMENTADO_20 */
    {0x3FF2u,0u,0x0000u,1u,0x3C00u,1u,0x3BF4u}, /* LEER_LAST */
    {0x3C02u,0u,0x0000u,1u,0x3C00u,0u,0x0000u}, /* LEER_STATUS */
    {0x3FF0u,0u,0x0000u,1u,0x3800u,1u,0x0000u}, /* RECUPERACION */
    {0x3BF5u,1u,0x0001u,1u,0x3C00u,0u,0x0000u}, /* NO_IMPLEMENTADO_21 */
    {0x3FF2u,0u,0x0000u,1u,0x3C00u,1u,0x3BF5u}, /* LEER_LAST */
    {0x3C02u,0u,0x0000u,1u,0x3C00u,0u,0x0000u}, /* LEER_STATUS */
    {0x3FF0u,0u,0x0000u,1u,0x3800u,1u,0x0000u}, /* RECUPERACION */
    {0x3801u,0u,0x0000u,1u,0x3C00u,0u,0x0000u}, /* TR_INCORRECTO_1 */
    {0x3FF2u,0u,0x0000u,1u,0x3C00u,1u,0x3801u}, /* LEER_LAST */
    {0x3C02u,0u,0x0000u,1u,0x3C00u,0u,0x0000u}, /* LEER_STATUS */
    {0x3FF0u,0u,0x0000u,1u,0x3800u,1u,0x0000u}, /* RECUPERACION */
    {0x3803u,0u,0x0000u,1u,0x3C00u,0u,0x0000u}, /* TR_INCORRECTO_3 */
    {0x3FF2u,0u,0x0000u,1u,0x3C00u,1u,0x3803u}, /* LEER_LAST */
    {0x3C02u,0u,0x0000u,1u,0x3C00u,0u,0x0000u}, /* LEER_STATUS */
    {0x3FF0u,0u,0x0000u,1u,0x3800u,1u,0x0000u}, /* RECUPERACION */
    {0x3806u,0u,0x0000u,1u,0x3C00u,0u,0x0000u}, /* TR_INCORRECTO_6 */
    {0x3FF2u,0u,0x0000u,1u,0x3C00u,1u,0x3806u}, /* LEER_LAST */
    {0x3C02u,0u,0x0000u,1u,0x3C00u,0u,0x0000u}, /* LEER_STATUS */
    {0x3FF0u,0u,0x0000u,1u,0x3800u,1u,0x0000u}, /* RECUPERACION */
    {0x3808u,0u,0x0000u,1u,0x3C00u,0u,0x0000u}, /* TR_INCORRECTO_8 */
    {0x3FF2u,0u,0x0000u,1u,0x3C00u,1u,0x3808u}, /* LEER_LAST */
    {0x3C02u,0u,0x0000u,1u,0x3C00u,0u,0x0000u}, /* LEER_STATUS */
    {0x3FF0u,0u,0x0000u,1u,0x3800u,1u,0x0000u}, /* RECUPERACION */
    {0x3BF0u,1u,0xBEEFu,1u,0x3C00u,0u,0x0000u}, /* TR_INCORRECTO_16 */
    {0x3FF2u,0u,0x0000u,1u,0x3C00u,1u,0x3BF0u}, /* LEER_LAST */
    {0x3C02u,0u,0x0000u,1u,0x3C00u,0u,0x0000u}, /* LEER_STATUS */
    {0x3FF0u,0u,0x0000u,1u,0x3800u,1u,0x0000u}, /* RECUPERACION */
    {0x3BF2u,1u,0xBEEFu,1u,0x3C00u,0u,0x0000u}, /* TR_INCORRECTO_18 */
    {0x3FF2u,0u,0x0000u,1u,0x3C00u,1u,0x3BF2u}, /* LEER_LAST */
    {0x3C02u,0u,0x0000u,1u,0x3C00u,0u,0x0000u}, /* LEER_STATUS */
    {0x3FF0u,0u,0x0000u,1u,0x3800u,1u,0x0000u}, /* RECUPERACION */
    {0x3BF3u,1u,0xBEEFu,1u,0x3C00u,0u,0x0000u}, /* TR_INCORRECTO_19 */
    {0x3FF2u,0u,0x0000u,1u,0x3C00u,1u,0x3BF3u}, /* LEER_LAST */
    {0x3C02u,0u,0x0000u,1u,0x3C00u,0u,0x0000u}, /* LEER_STATUS */
    {0x3FF0u,0u,0x0000u,1u,0x3800u,1u,0x0000u}, /* RECUPERACION */
    {0x3FF1u,0u,0x0000u,1u,0x3C00u,0u,0x0000u}, /* TR_INCORRECTO_17 */
    {0x3FF2u,0u,0x0000u,1u,0x3C00u,1u,0x3FF1u}, /* LEER_LAST */
    {0x3C02u,0u,0x0000u,1u,0x3C00u,0u,0x0000u}, /* LEER_STATUS */
    {0x3FF0u,0u,0x0000u,1u,0x3800u,1u,0x0000u}, /* RECUPERACION */
    {0xFC02u,0u,0x0000u,0u,0x0000u,0u,0x0000u}, /* BROADCAST_NO_PERMITIDO_2 */
    {0x3FF2u,0u,0x0000u,1u,0x3C10u,1u,0xFC02u}, /* LEER_LAST */
    {0x3C02u,0u,0x0000u,1u,0x3C10u,0u,0x0000u}, /* LEER_STATUS */
    {0x3FF0u,0u,0x0000u,1u,0x3800u,1u,0x0000u}, /* RECUPERACION */
    {0xFC10u,0u,0x0000u,0u,0x0000u,0u,0x0000u}, /* BROADCAST_NO_PERMITIDO_16 */
    {0x3FF2u,0u,0x0000u,1u,0x3C10u,1u,0xFC10u}, /* LEER_LAST */
    {0x3C02u,0u,0x0000u,1u,0x3C10u,0u,0x0000u}, /* LEER_STATUS */
    {0x3FF0u,0u,0x0000u,1u,0x3800u,1u,0x0000u}, /* RECUPERACION */
    {0xFC12u,0u,0x0000u,0u,0x0000u,0u,0x0000u}, /* BROADCAST_NO_PERMITIDO_18 */
    {0x3FF2u,0u,0x0000u,1u,0x3C10u,1u,0xFC12u}, /* LEER_LAST */
    {0x3C02u,0u,0x0000u,1u,0x3C10u,0u,0x0000u}, /* LEER_STATUS */
    {0x3FF0u,0u,0x0000u,1u,0x3800u,1u,0x0000u}, /* RECUPERACION */
    {0xFC13u,0u,0x0000u,0u,0x0000u,0u,0x0000u}, /* BROADCAST_NO_PERMITIDO_19 */
    {0x3FF2u,0u,0x0000u,1u,0x3C10u,1u,0xFC13u}, /* LEER_LAST */
    {0x3C02u,0u,0x0000u,1u,0x3C10u,0u,0x0000u}, /* LEER_STATUS */
    {0x3FF0u,0u,0x0000u,1u,0x3800u,1u,0x0000u}, /* RECUPERACION */
    {0xFBF4u,1u,0x0001u,0u,0x0000u,0u,0x0000u}, /* BROADCAST_NO_IMPLEMENTADO_20 */
    {0x3FF2u,0u,0x0000u,1u,0x3C10u,1u,0xFBF4u}, /* LEER_LAST */
    {0x3C02u,0u,0x0000u,1u,0x3C10u,0u,0x0000u}, /* LEER_STATUS */
    {0x3FF0u,0u,0x0000u,1u,0x3800u,1u,0x0000u}, /* RECUPERACION */
    {0xA409u,0u,0x0000u,0u,0x0000u,0u,0x0000u}, /* RESERVADO_AJENO_TX */
    {0x3FF2u,0u,0x0000u,1u,0x3800u,1u,0x3FF0u}, /* LEER_LAST */
    {0x3C02u,0u,0x0000u,1u,0x3800u,0u,0x0000u}, /* LEER_STATUS */
    {0x3FF0u,0u,0x0000u,1u,0x3800u,1u,0x0000u}, /* RECUPERACION */
    {0xA3F6u,1u,0x1234u,0u,0x0000u,0u,0x0000u}, /* RESERVADO_AJENO_RX */
    {0x3FF2u,0u,0x0000u,1u,0x3800u,1u,0x3FF0u}, /* LEER_LAST */
    {0x3C02u,0u,0x0000u,1u,0x3800u,0u,0x0000u}, /* LEER_STATUS */
    {0x3FF0u,0u,0x0000u,1u,0x3800u,1u,0x0000u}, /* RECUPERACION */
    {0x3816u,0u,0x0000u,0u,0x0000u,0u,0x0000u}, /* RESERVADO_DATA_FALTANTE */
    {0x3FF2u,0u,0x0000u,1u,0x3C00u,1u,0x3816u}, /* LEER_LAST */
    {0x3C02u,0u,0x0000u,1u,0x3C00u,0u,0x0000u}, /* LEER_STATUS */
    {0x3FF0u,0u,0x0000u,1u,0x3800u,1u,0x0000u}, /* RECUPERACION */
    {0x3BF1u,0u,0x0000u,0u,0x0000u,0u,0x0000u}, /* MC17_DATA_FALTANTE */
    {0x3FF2u,0u,0x0000u,1u,0x3C00u,1u,0x3BF1u}, /* LEER_LAST */
    {0x3C02u,0u,0x0000u,1u,0x3C00u,0u,0x0000u}, /* LEER_STATUS */
    {0x3FF0u,0u,0x0000u,1u,0x3800u,1u,0x0000u}, /* RECUPERACION */
    {0xF811u,0u,0x0000u,0u,0x0000u,0u,0x0000u}, /* MC17_BROADCAST_DATA_FALTANTE */
    {0x3FF2u,0u,0x0000u,1u,0x3C10u,1u,0xF811u}, /* LEER_LAST */
    {0x3C02u,0u,0x0000u,1u,0x3C10u,0u,0x0000u}, /* LEER_STATUS */
    {0x3FF0u,0u,0x0000u,1u,0x3800u,1u,0x0000u}, /* RECUPERACION */
};
#define NEG_COUNT ((unsigned)(sizeof(reject_cases)/sizeof(reject_cases[0])))
static bool run_reject_case(unsigned tx,const reject_case_t *c)
{
    mil1553_rx_clear();pio1->fdebug=RXSTALL_MASK;
    mil1553_tx_send_word(BUS_1553_SYNC_CMD_STATUS,c->cmd);
    if(c->n_tx){
        mil1553_tx_send_word(BUS_1553_SYNC_DATA,c->tx_data);
        mil1553_tx_wait_idle();
        mil1553_rx_cmd_status_rearm();
    }
    uint64_t start=time_us_64();
    unsigned ns=0,nd=0;uint16_t status=0,data=0;
    bool echo=false,echo_ok=false,sp=true,dp=true,ordered=true;
    while(time_us_64()-start<RESPONSE_TIMEOUT_US){
        if(mil1553_rx_cmd_status_available()){
            uint16_t w;bool par;decode(mil1553_rx_get_cmd_status(),&w,&par);
            if(!c->n_tx && !echo && !ns && w==c->cmd){echo=true;echo_ok=par;}
            else{if(!ns)status=w;ns++;sp &= par;}
        }
        /* Con DATA propia, el BM es el observador independiente de DATA.
           El receptor DATA del BC puede estar fuera de fase en BC->RT. */
        if(!c->n_tx && mil1553_rx_data_available()){
            uint16_t w;bool par;decode(mil1553_rx_get_data(),&w,&par);
            if(!nd)data=w;nd++;dp &= par;ordered &= ns!=0u;
        }
        tight_loop_contents();
    }
    bool stall=(pio1->fdebug&RXSTALL_MASK)!=0u;
    bool pass=(c->n_tx || echo_ok) && ns==c->n_status && (!ns || status==c->status) &&
              sp && dp && ordered && !stall && nd==c->n_rx && (!nd || data==c->rx_data);
    printf("NEG BC TX %u | CMD=%04X | OUT=%u | OV=%04X | ECHO=%u | CS=%u | STATUS=%04X | SP=%u | DATA=%u | VALUE=%04X | DP=%u | ORDER=%u | STALL=%u | %s\n",
            tx,(unsigned)c->cmd,c->n_tx,(unsigned)c->tx_data,echo_ok,ns,(unsigned)status,sp,nd,(unsigned)data,dp,ordered,stall,pass?"OK":"BAD");
    return pass;
}

static void esperar_orden_usb(int orden)
{
    for (;;) {
        printf("ARRANQUE BC ESPERA %c\n", orden);
        if (getchar_timeout_us(500000u) == orden) return;
    }
}

int main(void){
    set_sys_clock_khz(120000,true);
    stdio_init_all();
    esperar_orden_usb('I');
    prepare_test_patterns();
    mil1553_rx_init();
    mil1553_tx_init();
    /* No transmitir hasta que RT y BM hayan confirmado que escuchan. */
    esperar_orden_usb('S');
    /* Rearme solo fuera del ensayo, con el bus sin trafico deliberado.
     * Descarta residuos de las inicializaciones de GPIO de otros nodos. */
    mil1553_rx_clear();
    mil1553_rx_cmd_status_rearm();
    mil1553_rx_data_rearm();
    mil1553_rx_clear();
    pio1->fdebug=RXSTALL_MASK;
    sleep_ms(10);
    printf("ARRANQUE BC INICIO\n");
    uint32_t test_passes=0, silence_ok=0, unexpected=0;
    mode_stats_t mc2={0},mc18={0},mc8={0},mc1={0},mc17={0},mc3={0},mc19={0},mc6={0},mc7={0},mc16={0};
    unsigned probes_ok=0;
    uint32_t rt_tx_occurrence[MAX_WC]={0};
    uint32_t broadcast_sent=0,broadcast_quiet=0,broadcast_words=0,broadcast_status=0;
    uint32_t started[2]={0},ok[2]={0},status_rx[2]={0},status_ok[2]={0},status_timeout[2]={0},status_parity_err[2]={0};
    uint32_t expected_rx=0, coverage[2][MAX_WC]={0}, coverage_ok[2][MAX_WC]={0};
    uint32_t cmd_echo_ok=0,tx_data=0,rx_data=0,correct_data=0,data_mismatch=0,data_parity_err=0,data_timeout=0,stall_count=0,global_fifo=0;
    printf("\nBC - TEST DIAG STATUS 230 / MC16 SR / MC6 MC7 TF / MC3 MC19 BIT / MC1 MC17 SYNC / MC8 / MC18 / MC2 / BROADCAST\nTransacciones: %u\n",TEST_TRANSACTIONS);
    for(uint32_t tx=1;tx<=TEST_TRANSACTIONS;tx++){
        const test_case_t *c=scheduled_case(tx);
        if(c->bcr>=0){
            mode_stats_t *m=c->field==MODE_TRANSMIT_VECTOR?&mc16:c->field==MODE_INHIBIT_TF?&mc6:c->field==MODE_OVERRIDE_TF?&mc7:c->field==MODE_TRANSMIT_LAST_COMMAND?&mc18:(c->field==MODE_RESET_RT?&mc8:
                (c->field==MODE_SYNC?&mc1:(c->field==MODE_SYNC_DATA?&mc17:(c->field==MODE_SELF_TEST?&mc3:(c->field==MODE_TRANSMIT_BIT?&mc19:&mc2)))));
            bool pass=c->field==MODE_SYNC_DATA?run_sync17(tx,c,m):run_mode(tx,c,m);
            if(pass)test_passes++;else unexpected++;
            if(c->field==MODE_RESET_RT && (c->rt==TEST_RT_ADDRESS || c->rt==BROADCAST_ADDRESS))
                for(unsigned w=0;w<MAX_WC;w++)rt_tx_occurrence[w]=0u;
            sleep_ms(INTER_TRANSACTION_MS);
            continue;
        }
        unsigned tr=c->tr,wc=c->field,sa=c->sa,rt=c->rt;
        bool broadcast=(rt==BROADCAST_ADDRESS && tr==BUS_1553_TR_BC_TO_RT);
        bool expect_reply=(rt==TEST_RT_ADDRESS);
        uint16_t command=BUS_1553_CMD_MAKE(rt,tr,sa,wc);
        const uint16_t status_expected=BUS_1553_STATUS_MAKE(rt,false)|c->flags;
        const uint16_t *mask=test_patterns[tr][wc-1u];
        uint16_t pattern[MAX_WC],seed=0u;
        const bool probe=sync_probe_expected(tx,pattern);
        if(tr==BUS_1553_TR_BC_TO_RT){
            seed=make_seed(tr,wc,coverage[tr][wc-1u]);

            // Diagnostico: intercambio de DATA para aislar perdidas de STATUS en BM.
            if(wc == 1u){
                switch(tx){
                    case 52u:  seed = 0xBCADu; break;
                    case 103u: seed = 0x40F6u; break;
                    case 189u: seed = 0x6DB6u; break;
                    case 230u: seed = 0xFCF8u; break;
                    default: break;
                }
            }
            if((sa==TF_FAULT_SA||sa==SR_SET_SA||sa==SR_ACK_SA) && wc==1u)seed=c->last; /* comando de prueba SA28 */
            if(tx>348u)seed=c->last;
            for(unsigned i=0;i<wc;i++)pattern[i]=seed^mask[i];
        }
        bool echo_seen=false,echo_valid=false,status_seen=false,status_valid=false,data_valid=true;
        uint16_t status=0,received[MAX_WC]={0}; bool parity[MAX_WC]={0};
        uint32_t count=0,fifo_max=0;
        uint64_t status_us=0,first_data_us=0;
        mil1553_rx_clear(); pio1->fdebug=RXSTALL_MASK;
        started[tr]++;
        coverage[tr][wc-1u]++;
        uint16_t expected_seed=0u;
        if(tr==BUS_1553_TR_RT_TO_BC && expect_reply){
            expected_rx+=wc;
            if(!probe)expected_seed=make_seed(tr,wc,rt_tx_occurrence[wc-1u]++);
            if(tx>348u)expected_seed=c->last;
        }
        uint64_t start_us=time_us_64();
        mil1553_tx_send_word(BUS_1553_SYNC_CMD_STATUS,command);
        if(tr==BUS_1553_TR_BC_TO_RT){
            // Secuencia validada: bloque continuo, luego rearme ligero de SM0.
            for(unsigned i=0;i<wc;i++) mil1553_tx_send_word(BUS_1553_SYNC_DATA,pattern[i]);
            tx_data+=wc;
            mil1553_tx_wait_idle();
            mil1553_rx_cmd_status_rearm();
            start_us=time_us_64();
            // SM1 no se usa en esta direccion.
        }
        while(time_us_64()-start_us<RESPONSE_TIMEOUT_US){
            if(!status_seen && mil1553_rx_cmd_status_available()){
                uint16_t w;bool p;decode(mil1553_rx_get_cmd_status(),&w,&p);
                if(tr==BUS_1553_TR_RT_TO_BC && !echo_seen && w==command){
                    echo_seen=true;echo_valid=p;if(p)cmd_echo_ok++;
                }else{
                    status_seen=true;status=w;status_us=time_us_64();status_rx[tr]++;
                    if(!p)status_parity_err[tr]++;
                    status_valid=p && w==status_expected;
                    if(status_valid)status_ok[tr]++;
                }
            }
            if(tr==BUS_1553_TR_RT_TO_BC){
                uint32_t level=pio_sm_get_rx_fifo_level(pio1,1u);
                if(level>fifo_max)fifo_max=level;
                if(count<wc && mil1553_rx_data_available()){
                    uint16_t w;bool p;decode(mil1553_rx_get_data(),&w,&p);
                    if(!count)first_data_us=time_us_64();
                    received[count]=w;parity[count]=p;rx_data++;
                    if(!probe){
                        if(count==0u){
                            seed=w;
                            if(expect_reply && seed!=expected_seed){data_mismatch++;data_valid=false;}
                        }
                        pattern[count]=seed^mask[count];
                    }
                    if(!p){data_parity_err++;data_valid=false;}
                    if(w!=pattern[count]){data_mismatch++;data_valid=false;}
                    if(p && w==pattern[count])correct_data++;
                    count++;
                }
            }
            if(status_seen && (tr==BUS_1553_TR_BC_TO_RT || count==wc))break;
            tight_loop_contents();
        }
        // Diagnostico RX DATA solo para RT -> BC: en BC -> RT SM1 no se lee.
        bool stalled=false;uint32_t pc=0;
        if(tr==BUS_1553_TR_RT_TO_BC){
            stalled=(pio1->fdebug&RXSTALL_MASK)!=0;
            pc=pio_sm_get_pc(pio1,1u);
            if(stalled)stall_count++;
            if(fifo_max>global_fifo)global_fifo=fifo_max;
            if(count!=wc)data_timeout++;
        }
        if(!status_seen && !broadcast)status_timeout[tr]++;
        bool valid=expect_reply && status_valid && (tr==BUS_1553_TR_BC_TO_RT || (echo_valid && data_valid && count==wc));
        if(valid){ok[tr]++;coverage_ok[tr][wc-1u]++;}
        if(probe){
            if(valid)probes_ok++;
            printf("SYNC PROBE TX %lu | REF=0x%04X | GEN=%u | MC=%u | %s\n",
                   (unsigned long)tx,(unsigned)received[0],(unsigned)received[1],(unsigned)received[2],valid?"OK":"BAD");
        }
        bool quiet=!status_seen && count==0u && !stalled && (tr==0u || echo_valid);
        bool pass=expect_reply?valid:quiet;
        if(pass)test_passes++;else unexpected++;
        if(broadcast){
            broadcast_sent++;
            broadcast_words+=wc;
            if(quiet){broadcast_quiet++;coverage_ok[tr][wc-1u]++;}
            if(status_seen)broadcast_status++;
        }else if(!expect_reply && quiet)silence_ok++;
        sa_record(tr,sa,wc,valid || (broadcast && quiet));
        if(tx>264u)printf("TF NORMAL TX %lu | CMD=0x%04X | STATUS=0x%04X | PRESENT=%u | %s\n",
            (unsigned long)tx,(unsigned)command,(unsigned)status,status_seen?1u:0u,pass?"OK":"BAD");
        if(tr==BUS_1553_TR_BC_TO_RT)signature_add(tr,command,pattern,wc);
        else signature_add(tr,command,received,count);
        printf("\nTX %lu | %s | CMD=0x%04X | WC=%u | %s\n",(unsigned long)tx,direction(tr),(unsigned)command,wc,valid?"OK":(broadcast && quiet?"BROADCAST_SIN_STATUS":(!expect_reply && quiet?"SILENCIO_OK":"BAD")));
        printf("RT=%u SA=%u | Esperado=%s | ENSAYO=%s\n",rt,sa,expect_reply?"RESPUESTA":(broadcast?"BROADCAST SIN STATUS":"SILENCIO"),pass?"OK":"BAD");
        if(tr==BUS_1553_TR_BC_TO_RT || count)printf("SEMILLA=0x%04X (%s)\n",(unsigned)seed,tr?"RX":"TX");
        if(status_seen)printf("STATUS=0x%04X | valido=%s\n",(unsigned)status,status_valid?"SI":"NO");
        else printf("STATUS NO RECIBIDO\n");
        if(tr==BUS_1553_TR_RT_TO_BC){
            printf("CMD echo=%s | DATA=%lu/%u | FIFO max=%lu/8 | RXSTALL=%s | PC=%lu\n",echo_valid?"OK":"ERROR",(unsigned long)count,wc,(unsigned long)fifo_max,stalled?"SI":"NO",(unsigned long)pc);
            if(status_seen && count && first_data_us>=status_us)printf("STATUS a RX1: %llu us\n",(unsigned long long)(first_data_us-status_us));
            if(tx<=TEST_TRANSACTIONS || !valid){
                for(unsigned i=0;i<count;i++)printf("DATA%02u RX=0x%04X ESP=0x%04X PAR=%s\n",i+1,(unsigned)received[i],(unsigned)pattern[i],parity[i]?"OK":"ERROR");
            }
        }
        sleep_ms(INTER_TRANSACTION_MS);
    }
    unsigned neg_pass=0;
    printf("\n--- ENSAYO RECHAZOS (separado de regresion 540) ---\n");
    for(unsigned i=0;i<NEG_COUNT;i++){
        if(run_reject_case(TEST_TRANSACTIONS+i+1u,&reject_cases[i]))neg_pass++;
        sleep_ms(INTER_TRANSACTION_MS);
    }
    printf("NEG BC conformes: %u/%u\n",neg_pass,NEG_COUNT);
    printf("NEG BC total COMMAND: %u\n",TEST_TRANSACTIONS+NEG_COUNT);
    printf("\nBC - RESULTADO DIAG STATUS 230 / MC16 SR / MC6 MC7 TF / MC3 MC19 BIT / MC1 MC17 SYNC / MC8 / MC18 / MC2 / BROADCAST\n");
    for(unsigned tr=0;tr<2;tr++){
        printf("\n%s\nIniciadas: %lu\nRespuestas OK: %lu\nSin respuesta valida (incluye silencios previstos): %lu\nSTATUS recibidos: %lu\nSTATUS correctos: %lu\nSTATUS paridad error: %lu\nTimeout STATUS: %lu\n",direction(tr),(unsigned long)started[tr],(unsigned long)ok[tr],(unsigned long)(started[tr]-ok[tr]),(unsigned long)status_rx[tr],(unsigned long)status_ok[tr],(unsigned long)status_parity_err[tr],(unsigned long)status_timeout[tr]);
    }
    printf("\nCMD enviados: %lu\nCMD echo OK (RT -> BC): %lu\nDATA enviados: %lu\nDATA esperados RX: %lu\nDATA recibidos: %lu\nDATA compatibles (semilla: solo paridad): %lu\nDATA mismatch: %lu\nDATA error paridad: %lu\nTimeout DATA: %lu\nFIFO max RX DATA: %lu/8\nTX con RXSTALL RX DATA: %lu\n",(unsigned long)(started[0]+started[1]+mc2.started+mc18.started+mc8.started+mc1.started+mc17.started+mc3.started+mc19.started+mc6.started+mc7.started+mc16.started),(unsigned long)cmd_echo_ok,(unsigned long)tx_data,(unsigned long)expected_rx,(unsigned long)rx_data,(unsigned long)correct_data,(unsigned long)data_mismatch,(unsigned long)data_parity_err,(unsigned long)data_timeout,(unsigned long)global_fifo,(unsigned long)stall_count);
    printf("\n--- COBERTURA WC (OK / iniciadas) ---\nWC | BC->RT | RT->BC\n");
    for(unsigned i=0;i<MAX_WC;i++)printf("%2u | %lu/%lu | %lu/%lu\n",i+1,(unsigned long)coverage_ok[0][i],(unsigned long)coverage[0][i],(unsigned long)coverage_ok[1][i],(unsigned long)coverage[1][i]);
    printf("\nRespuestas validas: %lu/%u\nSilencios esperados OK: %lu/%u\nResultados conformes: %lu/%u\nFallos inesperados: %lu\n",(unsigned long)(ok[0]+ok[1]),EXPECTED_REPLIES,(unsigned long)silence_ok,EXPECTED_FOREIGN,(unsigned long)test_passes,TEST_TRANSACTIONS,(unsigned long)unexpected);
    printf("Broadcast enviados: %lu/%u\nBroadcast sin STATUS: %lu/%u\nBroadcast DATA enviados: %lu\nBroadcast STATUS inesperados: %lu\n",(unsigned long)broadcast_sent,EXPECTED_BROADCAST,(unsigned long)broadcast_quiet,EXPECTED_BROADCAST,(unsigned long)broadcast_words,(unsigned long)broadcast_status);
    printf("MC2 enviados: %lu/%u\nMC2 correctos: %lu/%u\nMC2 BCR=0 correctos: %lu\nMC2 BCR=1 correctos: %lu\nMC2 STATUS faltantes: %lu\nMC2 DATA inesperados: %lu\nMC2 CMD/STATUS extra: %lu\nMC2 errores paridad: %lu\n",
           (unsigned long)mc2.started,EXPECTED_MC2,(unsigned long)mc2.ok,EXPECTED_MC2,
           (unsigned long)mc2.bcr0,(unsigned long)mc2.bcr1,(unsigned long)mc2.missing,
           (unsigned long)mc2.unexpected_data,(unsigned long)mc2.unexpected_cs,(unsigned long)mc2.parity_errors);
    printf("MC18 enviados: %lu/%u\nMC18 correctos: %lu/%u\nMC18 BCR=0 correctos: %lu\nMC18 BCR=1 correctos: %lu\nMC18 DATA recibidos: %lu\nMC18 STATUS faltantes: %lu\nMC18 DATA faltantes: %lu\nMC18 DATA inesperados: %lu\nMC18 LAST mismatch: %lu\nMC18 CMD/STATUS extra: %lu\nMC18 errores paridad: %lu\n",
           (unsigned long)mc18.started,EXPECTED_MC18,(unsigned long)mc18.ok,EXPECTED_MC18,
           (unsigned long)mc18.bcr0,(unsigned long)mc18.bcr1,(unsigned long)mc18.words,
           (unsigned long)mc18.missing,(unsigned long)mc18.missing_data,(unsigned long)mc18.unexpected_data,
           (unsigned long)mc18.data_mismatch,(unsigned long)mc18.unexpected_cs,(unsigned long)mc18.parity_errors);
    printf("MC8 enviados: %lu/%u\nMC8 correctos: %lu/%u\nMC8 individuales OK: %lu/6\nMC8 broadcast OK: %lu/5\nMC8 ajenos OK: %lu/2\nMC8 STATUS faltantes: %lu\nMC8 STATUS inesperados: %lu\nMC8 DATA inesperados: %lu\nMC8 CMD/STATUS extra: %lu\nMC8 errores paridad: %lu\n",
           (unsigned long)mc8.started,EXPECTED_MC8,(unsigned long)mc8.ok,EXPECTED_MC8,
           (unsigned long)mc8.individual_ok,(unsigned long)mc8.broadcast_ok,(unsigned long)mc8.foreign_ok,
           (unsigned long)mc8.missing,(unsigned long)mc8.unexpected_status,(unsigned long)mc8.unexpected_data,
           (unsigned long)mc8.unexpected_cs,(unsigned long)mc8.parity_errors);
    printf("SYNC lecturas OK: %u/%u\n",probes_ok,EXPECTED_PROBES);
    printf("MC1 enviados: %lu/%u\nMC1 correctos: %lu/%u\nMC1 individuales OK: %lu/2\nMC1 broadcast OK: %lu/2\nMC1 ajenos OK: %lu/2\nMC1 STATUS faltantes: %lu\nMC1 STATUS inesperados: %lu\nMC1 DATA inesperados: %lu\nMC1 CMD/STATUS extra: %lu\nMC1 errores paridad: %lu\n",
           (unsigned long)mc1.started,EXPECTED_MC1,(unsigned long)mc1.ok,EXPECTED_MC1,
           (unsigned long)mc1.individual_ok,(unsigned long)mc1.broadcast_ok,(unsigned long)mc1.foreign_ok,
           (unsigned long)mc1.missing,(unsigned long)mc1.unexpected_status,(unsigned long)mc1.unexpected_data,
           (unsigned long)mc1.unexpected_cs,(unsigned long)mc1.parity_errors);
    printf("MC17 enviados: %lu/%u\nMC17 correctos: %lu/%u\nMC17 individuales OK: %lu/2\nMC17 broadcast OK: %lu/2\nMC17 ajenos OK: %lu/2\nMC17 STATUS faltantes: %lu\nMC17 STATUS inesperados: %lu\nMC17 CMD/STATUS extra: %lu\nMC17 errores paridad: %lu\nMC17 DATA enviados: %lu\n",
           (unsigned long)mc17.started,EXPECTED_MC17,(unsigned long)mc17.ok,EXPECTED_MC17,
           (unsigned long)mc17.individual_ok,(unsigned long)mc17.broadcast_ok,(unsigned long)mc17.foreign_ok,
           (unsigned long)mc17.missing,(unsigned long)mc17.unexpected_status,(unsigned long)mc17.unexpected_cs,
           (unsigned long)mc17.parity_errors,(unsigned long)mc17.words);
    printf("MC3 enviados: %lu/%u\nMC3 correctos: %lu/%u\nMC3 individuales OK: %lu/3\nMC3 broadcast OK: %lu/2\nMC3 ajenos OK: %lu/2\nMC3 STATUS faltantes: %lu\nMC3 STATUS inesperados: %lu\nMC3 DATA inesperados: %lu\nMC3 CMD/STATUS extra: %lu\nMC3 errores paridad: %lu\n",
           (unsigned long)mc3.started,EXPECTED_MC3,(unsigned long)mc3.ok,EXPECTED_MC3,
           (unsigned long)mc3.individual_ok,(unsigned long)mc3.broadcast_ok,(unsigned long)mc3.foreign_ok,
           (unsigned long)mc3.missing,(unsigned long)mc3.unexpected_status,(unsigned long)mc3.unexpected_data,(unsigned long)mc3.unexpected_cs,(unsigned long)mc3.parity_errors);
    printf("MC19 enviados: %lu/%u\nMC19 correctos: %lu/%u\nMC19 individuales OK: %lu/15\nMC19 ajenos OK: %lu/2\nMC19 STATUS faltantes: %lu\nMC19 STATUS inesperados: %lu\nMC19 DATA recibidos: %lu\nMC19 DATA faltantes: %lu\nMC19 DATA inesperados: %lu\nMC19 BIT mismatch: %lu\nMC19 CMD/STATUS extra: %lu\nMC19 errores paridad: %lu\n",
           (unsigned long)mc19.started,EXPECTED_MC19,(unsigned long)mc19.ok,EXPECTED_MC19,
           (unsigned long)mc19.individual_ok,(unsigned long)mc19.foreign_ok,(unsigned long)mc19.missing,
           (unsigned long)mc19.unexpected_status,(unsigned long)mc19.words,(unsigned long)mc19.missing_data,
           (unsigned long)mc19.unexpected_data,(unsigned long)mc19.data_mismatch,(unsigned long)mc19.unexpected_cs,(unsigned long)mc19.parity_errors);
    printf("MC6 enviados: %lu/%u\nMC6 correctos: %lu/%u\nMC6 individuales OK: %lu/5\nMC6 broadcast OK: %lu/2\nMC6 ajenos OK: %lu/1\nMC6 STATUS faltantes: %lu\nMC6 STATUS inesperados: %lu\nMC6 DATA inesperados: %lu\nMC6 CMD/STATUS extra: %lu\nMC6 errores paridad: %lu\n",
           (unsigned long)mc6.started,EXPECTED_MC6,(unsigned long)mc6.ok,EXPECTED_MC6,
           (unsigned long)mc6.individual_ok,(unsigned long)mc6.broadcast_ok,(unsigned long)mc6.foreign_ok,
           (unsigned long)mc6.missing,(unsigned long)mc6.unexpected_status,(unsigned long)mc6.unexpected_data,(unsigned long)mc6.unexpected_cs,(unsigned long)mc6.parity_errors);
    printf("MC7 enviados: %lu/%u\nMC7 correctos: %lu/%u\nMC7 individuales OK: %lu/5\nMC7 broadcast OK: %lu/2\nMC7 ajenos OK: %lu/2\nMC7 STATUS faltantes: %lu\nMC7 STATUS inesperados: %lu\nMC7 DATA inesperados: %lu\nMC7 CMD/STATUS extra: %lu\nMC7 errores paridad: %lu\n",
           (unsigned long)mc7.started,EXPECTED_MC7,(unsigned long)mc7.ok,EXPECTED_MC7,
           (unsigned long)mc7.individual_ok,(unsigned long)mc7.broadcast_ok,(unsigned long)mc7.foreign_ok,
           (unsigned long)mc7.missing,(unsigned long)mc7.unexpected_status,(unsigned long)mc7.unexpected_data,(unsigned long)mc7.unexpected_cs,(unsigned long)mc7.parity_errors);
    printf("MC16 enviados: %lu/%u\nMC16 correctos: %lu/%u\nMC16 individuales OK: %lu/15\nMC16 ajenos OK: %lu/2\nMC16 STATUS faltantes: %lu\nMC16 STATUS inesperados: %lu\nMC16 DATA recibidos: %lu\nMC16 DATA faltantes: %lu\nMC16 DATA inesperados: %lu\nMC16 VECTOR mismatch: %lu\nMC16 CMD/STATUS extra: %lu\nMC16 errores paridad: %lu\n",
           (unsigned long)mc16.started,EXPECTED_MC16,(unsigned long)mc16.ok,EXPECTED_MC16,
           (unsigned long)mc16.individual_ok,(unsigned long)mc16.foreign_ok,(unsigned long)mc16.missing,
           (unsigned long)mc16.unexpected_status,(unsigned long)mc16.words,(unsigned long)mc16.missing_data,
           (unsigned long)mc16.unexpected_data,(unsigned long)mc16.data_mismatch,(unsigned long)mc16.unexpected_cs,(unsigned long)mc16.parity_errors);
    printf("Nota: firmas FNV64 incluyen solo transferencias DATA normales y broadcast; modos se validan aparte.\n");
    signature_print();
    printf("Transacciones conformes: %lu/%u\nFIN DEL INFORME BC\n",(unsigned long)test_passes,TEST_TRANSACTIONS);
    while(true)tight_loop_contents();
}