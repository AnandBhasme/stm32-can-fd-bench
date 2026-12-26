#include "main.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>

/* NODE_ROLE: 1 = Node A (Initiator)
 *            2 = Node B (Responder)
 * CAN_FD_MODE: 0 = Classical CAN 500 kbit/s, 8 B
 *              1 = ISO CAN FD + BRS 500 kbit/s / 2 Mbit/s, 64 B
 * BENCH_MODE:  0 = 1 Hz live ping-pong
 *              1 = Smoke (1,000) + RTT (10,000) + 10 s one-way throughput */
#ifndef NODE_ROLE
#define NODE_ROLE 1
#endif
#ifndef CAN_FD_MODE
#define CAN_FD_MODE 0
#endif
#ifndef BENCH_MODE
#define BENCH_MODE 0
#endif

#define ID_REQ   0x100U
#define ID_ECHO  0x101U
#define ID_TPUT  0x102U

#define SMOKE_COUNT  1000U
#define RTT_COUNT    10000U
#define TPUT_MS      10000U

#ifndef FD_PAYLOAD_BYTES
#define FD_PAYLOAD_BYTES 64
#endif

#if CAN_FD_MODE
#if (FD_PAYLOAD_BYTES == 8)
#define PAYLOAD_BYTES  8U
#define PAYLOAD_DLC    FDCAN_DLC_BYTES_8
#else
#define PAYLOAD_BYTES  64U
#define PAYLOAD_DLC    FDCAN_DLC_BYTES_64
#endif
#define FRAME_FMT      FDCAN_FD_CAN
#define FRAME_BRS      FDCAN_BRS_ON
#define ELEM_SIZE      FDCAN_DATA_BYTES_64
#else
#define PAYLOAD_BYTES  8U
#define PAYLOAD_DLC    FDCAN_DLC_BYTES_8
#define FRAME_FMT      FDCAN_CLASSIC_CAN
#define FRAME_BRS      FDCAN_BRS_OFF
#define ELEM_SIZE      FDCAN_DATA_BYTES_8
#endif

FDCAN_HandleTypeDef hfdcan1;
TIM_HandleTypeDef htim2;
COM_InitTypeDef BspCOMInit;

#if (NODE_ROLE == 1) && (BENCH_MODE == 1)
static uint32_t rtt_samples[RTT_COUNT];
#endif

static void SystemClock_Config(void);
static void MX_TIM2_Init(void);
static void MX_FDCAN1_Init(void);
static void print_fdcan_status(const char *tag);

static inline uint32_t micros(void)
{
  return __HAL_TIM_GET_COUNTER(&htim2);
}

#if (NODE_ROLE == 1)
static void build_payload(uint8_t *buf, uint32_t seq)
{
  buf[0] = (uint8_t)(seq & 0xFFU);
  buf[1] = (uint8_t)((seq >> 8) & 0xFFU);
  buf[2] = (uint8_t)((seq >> 16) & 0xFFU);
  buf[3] = (uint8_t)((seq >> 24) & 0xFFU);
  for (uint32_t i = 4; i < PAYLOAD_BYTES; i++)
  {
    buf[i] = (uint8_t)((seq + i * 17U) & 0xFFU);
  }
}
#endif

static uint32_t read_seq(const uint8_t *buf)
{
  return ((uint32_t)buf[0]) |
         ((uint32_t)buf[1] << 8) |
         ((uint32_t)buf[2] << 16) |
         ((uint32_t)buf[3] << 24);
}

static uint32_t take_rx_lost(void)
{
  if (__HAL_FDCAN_GET_FLAG(&hfdcan1, FDCAN_FLAG_RX_FIFO0_MESSAGE_LOST))
  {
    __HAL_FDCAN_CLEAR_FLAG(&hfdcan1, FDCAN_FLAG_RX_FIFO0_MESSAGE_LOST);
    return 1U;
  }
  return 0U;
}

static void print_fdcan_status(const char *tag)
{
  FDCAN_ProtocolStatusTypeDef psr = {0};
  FDCAN_ErrorCountersTypeDef ecr = {0};
  HAL_FDCAN_GetProtocolStatus(&hfdcan1, &psr);
  HAL_FDCAN_GetErrorCounters(&hfdcan1, &ecr);
  printf("[%s] LEC=%lu DLEC=%lu TEC=%lu REC=%lu EP=%lu BO=%lu\r\n",
         tag,
         (unsigned long)psr.LastErrorCode,
         (unsigned long)psr.DataLastErrorCode,
         (unsigned long)ecr.TxErrorCnt,
         (unsigned long)ecr.RxErrorCnt,
         (unsigned long)psr.ErrorPassive,
         (unsigned long)psr.BusOff);
}

#if (NODE_ROLE == 1) && (BENCH_MODE == 1)
static int cmp_u32(const void *a, const void *b)
{
  uint32_t x = *(const uint32_t *)a;
  uint32_t y = *(const uint32_t *)b;
  return (x > y) - (x < y);
}

static void run_echo_phase(const char *name, uint32_t count, int save_samples)
{
  uint8_t tx_buf[PAYLOAD_BYTES];
  uint8_t rx_buf[PAYLOAD_BYTES];
  FDCAN_TxHeaderTypeDef txh = {0};
  FDCAN_RxHeaderTypeDef rxh = {0};

  txh.Identifier          = ID_REQ;
  txh.IdType              = FDCAN_STANDARD_ID;
  txh.TxFrameType         = FDCAN_DATA_FRAME;
  txh.DataLength          = PAYLOAD_DLC;
  txh.ErrorStateIndicator = FDCAN_ESI_ACTIVE;
  txh.BitRateSwitch       = FRAME_BRS;
  txh.FDFormat            = FRAME_FMT;
  txh.TxEventFifoControl  = FDCAN_NO_TX_EVENTS;
  txh.MessageMarker       = 0;

  uint32_t ok = 0, timeouts = 0, mismatch = 0, tx_fail = 0, rx_lost = 0;
  uint64_t rtt_sum = 0;
  uint32_t rtt_min = 0xFFFFFFFFU, rtt_max = 0;

  /* Flush stale frames */
  while (HAL_FDCAN_GetRxFifoFillLevel(&hfdcan1, FDCAN_RX_FIFO0) > 0U)
  {
    HAL_FDCAN_GetRxMessage(&hfdcan1, FDCAN_RX_FIFO0, &rxh, rx_buf);
  }
  (void)take_rx_lost();

  printf("[A][%s] START count=%lu payload=%uB\r\n", name, (unsigned long)count, (unsigned)PAYLOAD_BYTES);
  uint32_t phase_t0 = HAL_GetTick();

  for (uint32_t seq = 1; seq <= count; seq++)
  {
    build_payload(tx_buf, seq);
    uint32_t t0 = micros();
    while (HAL_FDCAN_GetTxFifoFreeLevel(&hfdcan1) == 0U) {}
    if (HAL_FDCAN_AddMessageToTxFifoQ(&hfdcan1, &txh, tx_buf) != HAL_OK)
    {
      tx_fail++;
      continue;
    }

    uint32_t wait_ms = HAL_GetTick();
    int got = 0;
    while ((HAL_GetTick() - wait_ms) < 50U)
    {
      if (HAL_FDCAN_GetRxFifoFillLevel(&hfdcan1, FDCAN_RX_FIFO0) > 0U)
      {
        if (HAL_FDCAN_GetRxMessage(&hfdcan1, FDCAN_RX_FIFO0, &rxh, rx_buf) == HAL_OK)
        {
          uint32_t rtt = micros() - t0;
          if (memcmp(tx_buf, rx_buf, PAYLOAD_BYTES) == 0)
          {
            if (save_samples && ok < RTT_COUNT) rtt_samples[ok] = rtt;
            ok++;
            rtt_sum += rtt;
            if (rtt < rtt_min) rtt_min = rtt;
            if (rtt > rtt_max) rtt_max = rtt;
          }
          else
          {
            mismatch++;
          }
          got = 1;
          break;
        }
      }
    }
    if (!got) timeouts++;
    rx_lost += take_rx_lost();
    if ((seq & 0xFFU) == 0U) BSP_LED_Toggle(LED_GREEN);
  }

  uint32_t elapsed_ms = HAL_GetTick() - phase_t0;
  printf("[A][%s] DONE elapsed_ms=%lu ok=%lu timeouts=%lu mismatch=%lu tx_fail=%lu rx_lost=%lu\r\n",
         name, (unsigned long)elapsed_ms, (unsigned long)ok, (unsigned long)timeouts,
         (unsigned long)mismatch, (unsigned long)tx_fail, (unsigned long)rx_lost);

  if (ok > 0U)
  {
    uint32_t avg = (uint32_t)(rtt_sum / ok);
    if (save_samples)
    {
      qsort(rtt_samples, ok, sizeof(uint32_t), cmp_u32);
      uint32_t p50 = rtt_samples[ok / 2U];
      uint32_t p95 = rtt_samples[(uint32_t)((uint64_t)ok * 95U / 100U)];
      uint32_t p99 = rtt_samples[(uint32_t)((uint64_t)ok * 99U / 100U)];
      printf("[A][%s] RTT_US min=%lu p50=%lu avg=%lu p95=%lu p99=%lu max=%lu\r\n",
             name, (unsigned long)rtt_min, (unsigned long)p50, (unsigned long)avg,
             (unsigned long)p95, (unsigned long)p99, (unsigned long)rtt_max);
    }
    else
    {
      printf("[A][%s] RTT_US min=%lu avg=%lu max=%lu\r\n",
             name, (unsigned long)rtt_min, (unsigned long)avg, (unsigned long)rtt_max);
    }
  }
  print_fdcan_status(name);
}

static void run_throughput_phase(void)
{
  uint8_t tx_buf[PAYLOAD_BYTES];
  FDCAN_TxHeaderTypeDef txh = {0};

  txh.Identifier          = ID_TPUT;
  txh.IdType              = FDCAN_STANDARD_ID;
  txh.TxFrameType         = FDCAN_DATA_FRAME;
  txh.DataLength          = PAYLOAD_DLC;
  txh.ErrorStateIndicator = FDCAN_ESI_ACTIVE;
  txh.BitRateSwitch       = FRAME_BRS;
  txh.FDFormat            = FRAME_FMT;
  txh.TxEventFifoControl  = FDCAN_NO_TX_EVENTS;
  txh.MessageMarker       = 0;

  printf("[A][TPUT_TX] START duration_ms=%u payload=%uB\r\n", (unsigned)TPUT_MS, (unsigned)PAYLOAD_BYTES);

  uint32_t seq = 1;
  uint32_t tx_ok = 0;
  uint32_t tx_full = 0;
  uint32_t tx_err = 0;
  uint32_t t0_ms = HAL_GetTick();
  uint32_t t0_us = micros();

  while ((HAL_GetTick() - t0_ms) < TPUT_MS)
  {
    if (HAL_FDCAN_GetTxFifoFreeLevel(&hfdcan1) > 0U)
    {
      build_payload(tx_buf, seq);
      if (HAL_FDCAN_AddMessageToTxFifoQ(&hfdcan1, &txh, tx_buf) == HAL_OK)
      {
        tx_ok++;
        seq++;
      }
      else
      {
        tx_err++;
      }
    }
    else
    {
      tx_full++;
    }
  }

  /* Wait for last frames in Tx FIFO to finish on wire */
  while (HAL_FDCAN_GetTxFifoFreeLevel(&hfdcan1) < 32U) {}
  uint32_t elapsed_us = micros() - t0_us;
  uint32_t fps_x10 = (elapsed_us > 0U) ? (uint32_t)(((uint64_t)tx_ok * 10000000ULL) / elapsed_us) : 0U;
  uint64_t total_bytes = (uint64_t)tx_ok * PAYLOAD_BYTES;
  uint32_t bps = (elapsed_us > 0U) ? (uint32_t)((total_bytes * 1000000ULL) / elapsed_us) : 0U;

  printf("[A][TPUT_TX] DONE elapsed_us=%lu tx_ok=%lu payload_bytes=%lu tx_err=%lu tx_full_polls=%lu fps=%lu.%lu payload_Bps=%lu\r\n",
         (unsigned long)elapsed_us, (unsigned long)tx_ok,
         (unsigned long)total_bytes, (unsigned long)tx_err,
         (unsigned long)tx_full,
         (unsigned long)(fps_x10 / 10U), (unsigned long)(fps_x10 % 10U),
         (unsigned long)bps);
  print_fdcan_status("TPUT_TX");
}
#endif

int main(void)
{
  HAL_Init();
  SystemClock_Config();
  MX_TIM2_Init();
  HAL_TIM_Base_Start(&htim2);

  BSP_LED_Init(LED_GREEN);
  BSP_LED_Init(LED_YELLOW);
  BSP_LED_Init(LED_RED);

  BspCOMInit.BaudRate   = 115200;
  BspCOMInit.WordLength = COM_WORDLENGTH_8B;
  BspCOMInit.StopBits   = COM_STOPBITS_1;
  BspCOMInit.Parity     = COM_PARITY_NONE;
  BspCOMInit.HwFlowCtl  = COM_HWCONTROL_NONE;
  if (BSP_COM_Init(COM1, &BspCOMInit) != BSP_ERROR_NONE)
  {
    Error_Handler();
  }

  setvbuf(stdout, NULL, _IONBF, 0);

  printf("\r\n=== STM32H7A3ZI-Q CAN BENCH ===\r\n");
  printf("Role: %s | Mode: %s | Payload: %u B | Bench: %d | FDCAN clk: %lu Hz\r\n",
         (NODE_ROLE == 1) ? "A (INITIATOR)" : "B (RESPONDER)",
         CAN_FD_MODE ? "ISO CAN FD + BRS (500k/2M)" : "Classical CAN (500k)",
         (unsigned)PAYLOAD_BYTES,
         (int)BENCH_MODE,
         (unsigned long)HAL_RCCEx_GetPeriphCLKFreq(RCC_PERIPHCLK_FDCAN));

  MX_FDCAN1_Init();

  /* Filter 0: Echo/Request ID */
  FDCAN_FilterTypeDef filter = {0};
  filter.IdType       = FDCAN_STANDARD_ID;
  filter.FilterIndex  = 0;
  filter.FilterType   = FDCAN_FILTER_MASK;
  filter.FilterConfig = FDCAN_FILTER_TO_RXFIFO0;
  filter.FilterID1    = (NODE_ROLE == 1) ? ID_ECHO : ID_REQ;
  filter.FilterID2    = 0x7FFU;
  if (HAL_FDCAN_ConfigFilter(&hfdcan1, &filter) != HAL_OK)
  {
    printf("ERR: ConfigFilter 0 failed\r\n");
    Error_Handler();
  }

#if (NODE_ROLE == 2)
  /* Filter 1: Throughput sink ID 0x102 */
  filter.FilterIndex  = 1;
  filter.FilterID1    = ID_TPUT;
  filter.FilterID2    = 0x7FFU;
  if (HAL_FDCAN_ConfigFilter(&hfdcan1, &filter) != HAL_OK)
  {
    printf("ERR: ConfigFilter 1 failed\r\n");
    Error_Handler();
  }
#endif

  if (HAL_FDCAN_ConfigGlobalFilter(&hfdcan1,
                                   FDCAN_REJECT, FDCAN_REJECT,
                                   FDCAN_FILTER_REMOTE, FDCAN_FILTER_REMOTE) != HAL_OK)
  {
    printf("ERR: ConfigGlobalFilter failed\r\n");
    Error_Handler();
  }

  if (HAL_FDCAN_Start(&hfdcan1) != HAL_OK)
  {
    printf("ERR: HAL_FDCAN_Start failed\r\n");
    Error_Handler();
  }

  printf("FDCAN1 started in NORMAL mode. Ready.\r\n");
  BSP_LED_On(LED_YELLOW);

#if (NODE_ROLE == 2)
  /* -------------------- NODE B: RESPONDER / SINK -------------------- */
  uint32_t echo_ok = 0, echo_err = 0;
  uint32_t last_print = HAL_GetTick();
  uint32_t last_echo_ms = 0;
  uint32_t tput_active = 0;
  uint32_t tput_frames = 0, tput_gaps = 0, tput_dup = 0, tput_rx_lost = 0;
  uint32_t tput_expected_seq = 1;
  uint32_t tput_first_us = 0, tput_last_us = 0, tput_last_ms = 0;

  FDCAN_RxHeaderTypeDef rxh = {0};
  FDCAN_TxHeaderTypeDef txh = {0};
  uint8_t buf[PAYLOAD_BYTES];

  txh.Identifier          = ID_ECHO;
  txh.IdType              = FDCAN_STANDARD_ID;
  txh.TxFrameType         = FDCAN_DATA_FRAME;
  txh.DataLength          = PAYLOAD_DLC;
  txh.ErrorStateIndicator = FDCAN_ESI_ACTIVE;
  txh.BitRateSwitch       = FRAME_BRS;
  txh.FDFormat            = FRAME_FMT;
  txh.TxEventFifoControl  = FDCAN_NO_TX_EVENTS;
  txh.MessageMarker       = 0;

  while (1)
  {
    tput_rx_lost += take_rx_lost();
    while (HAL_FDCAN_GetRxFifoFillLevel(&hfdcan1, FDCAN_RX_FIFO0) > 0U)
    {
      if (HAL_FDCAN_GetRxMessage(&hfdcan1, FDCAN_RX_FIFO0, &rxh, buf) == HAL_OK)
      {
        if (rxh.Identifier == ID_REQ)
        {
          txh.DataLength = rxh.DataLength;
          if (HAL_FDCAN_AddMessageToTxFifoQ(&hfdcan1, &txh, buf) == HAL_OK)
          {
            echo_ok++;
            last_echo_ms = HAL_GetTick();
            if ((echo_ok & 0x7FU) == 0U || !BENCH_MODE) BSP_LED_Toggle(LED_GREEN);
          }
          else
          {
            echo_err++;
            BSP_LED_On(LED_RED);
          }
        }
        else if (rxh.Identifier == ID_TPUT)
        {
          uint32_t now_us = micros();
          uint32_t now_ms = HAL_GetTick();
          uint32_t seq = read_seq(buf);
          if (!tput_active)
          {
            tput_active = 1;
            tput_frames = 0;
            tput_gaps = 0;
            tput_dup = 0;
            tput_expected_seq = seq;
            tput_first_us = now_us;
          }
          if (seq > tput_expected_seq)
          {
            tput_gaps += (seq - tput_expected_seq);
            tput_expected_seq = seq + 1U;
          }
          else if (seq < tput_expected_seq)
          {
            tput_dup++;
          }
          else
          {
            tput_expected_seq = seq + 1U;
          }
          tput_frames++;
          tput_last_us = now_us;
          tput_last_ms = now_ms;
        }
      }
    }

    if (tput_active && (HAL_GetTick() - tput_last_ms) >= 1000U)
    {
      uint32_t dur_us = tput_last_us - tput_first_us;
      uint32_t fps_x10 = (dur_us > 0U) ? (uint32_t)(((uint64_t)tput_frames * 10000000ULL) / dur_us) : 0U;
      uint64_t total_bytes = (uint64_t)tput_frames * PAYLOAD_BYTES;
      uint32_t bps = (dur_us > 0U) ? (uint32_t)((total_bytes * 1000000ULL) / dur_us) : 0U;
      printf("[B][TPUT_RX] frames=%lu payload_bytes=%lu duration_us=%lu fps=%lu.%lu payload_Bps=%lu gaps=%lu dup=%lu rx_lost=%lu\r\n",
             (unsigned long)tput_frames,
             (unsigned long)total_bytes,
             (unsigned long)dur_us,
             (unsigned long)(fps_x10 / 10U), (unsigned long)(fps_x10 % 10U),
             (unsigned long)bps,
             (unsigned long)tput_gaps,
             (unsigned long)tput_dup,
             (unsigned long)tput_rx_lost);
      print_fdcan_status("TPUT_RX");
      tput_active = 0;
      tput_rx_lost = 0;
    }

    int echo_busy = BENCH_MODE && (echo_ok > 0U) && ((HAL_GetTick() - last_echo_ms) < 800U);
    if (!tput_active && !echo_busy && (HAL_GetTick() - last_print) >= 2000U)
    {
      last_print = HAL_GetTick();
      printf("[B] echoed=%lu tx_err=%lu ", (unsigned long)echo_ok, (unsigned long)echo_err);
      print_fdcan_status("PSR");
    }
  }

#elif (BENCH_MODE == 1)
  /* -------------------- NODE A: FULL BENCHMARK -------------------- */
  HAL_Delay(1500);
  run_echo_phase("SMOKE", SMOKE_COUNT, 0);
  HAL_Delay(500);
  run_echo_phase("RTT10K", RTT_COUNT, 1);
  HAL_Delay(500);
  run_throughput_phase();
  HAL_Delay(1500);
  printf("=== BENCH DONE ===\r\n");

  while (1)
  {
    BSP_LED_Toggle(LED_GREEN);
    HAL_Delay(500);
  }

#else
  /* -------------------- NODE A: 1 HZ PING-PONG -------------------- */
  uint32_t seq = 1, ok = 0, timeouts = 0, mismatch = 0;
  uint8_t tx_buf[PAYLOAD_BYTES];
  uint8_t rx_buf[PAYLOAD_BYTES];
  FDCAN_TxHeaderTypeDef txh = {0};
  FDCAN_RxHeaderTypeDef rxh = {0};

  txh.Identifier          = ID_REQ;
  txh.IdType              = FDCAN_STANDARD_ID;
  txh.TxFrameType         = FDCAN_DATA_FRAME;
  txh.DataLength          = PAYLOAD_DLC;
  txh.ErrorStateIndicator = FDCAN_ESI_ACTIVE;
  txh.BitRateSwitch       = FRAME_BRS;
  txh.FDFormat            = FRAME_FMT;
  txh.TxEventFifoControl  = FDCAN_NO_TX_EVENTS;
  txh.MessageMarker       = 0;

  HAL_Delay(500);

  while (1)
  {
    while (HAL_FDCAN_GetRxFifoFillLevel(&hfdcan1, FDCAN_RX_FIFO0) > 0U)
    {
      HAL_FDCAN_GetRxMessage(&hfdcan1, FDCAN_RX_FIFO0, &rxh, rx_buf);
    }

    build_payload(tx_buf, seq);
    uint32_t t0 = micros();
    if (HAL_FDCAN_AddMessageToTxFifoQ(&hfdcan1, &txh, tx_buf) != HAL_OK)
    {
      printf("[A] seq=%lu TX_QUEUE_FAIL\r\n", (unsigned long)seq);
      BSP_LED_On(LED_RED);
      print_fdcan_status("PSR");
      HAL_Delay(1000);
      seq++;
      continue;
    }

    uint32_t start_ms = HAL_GetTick();
    int got = 0;
    while ((HAL_GetTick() - start_ms) < 200U)
    {
      if (HAL_FDCAN_GetRxFifoFillLevel(&hfdcan1, FDCAN_RX_FIFO0) > 0U)
      {
        if (HAL_FDCAN_GetRxMessage(&hfdcan1, FDCAN_RX_FIFO0, &rxh, rx_buf) == HAL_OK)
        {
          uint32_t rtt_us = micros() - t0;
          if (memcmp(tx_buf, rx_buf, PAYLOAD_BYTES) == 0)
          {
            ok++;
            BSP_LED_Toggle(LED_GREEN);
            BSP_LED_Off(LED_RED);
            printf("[A] seq=%lu OK rtt=%lu us (ok=%lu to=%lu mis=%lu) ",
                   (unsigned long)seq, (unsigned long)rtt_us,
                   (unsigned long)ok, (unsigned long)timeouts, (unsigned long)mismatch);
            print_fdcan_status("PSR");
          }
          else
          {
            mismatch++;
            BSP_LED_On(LED_RED);
            printf("[A] seq=%lu MISMATCH got_seq=%lu\r\n",
                   (unsigned long)seq, (unsigned long)read_seq(rx_buf));
          }
          got = 1;
          break;
        }
      }
    }

    if (!got)
    {
      timeouts++;
      BSP_LED_On(LED_RED);
      printf("[A] seq=%lu TIMEOUT (ok=%lu to=%lu) ",
             (unsigned long)seq, (unsigned long)ok, (unsigned long)timeouts);
      print_fdcan_status("PSR");
    }

    seq++;
    HAL_Delay(1000);
  }
#endif
}

static void SystemClock_Config(void)
{
  RCC_OscInitTypeDef RCC_OscInitStruct = {0};
  RCC_ClkInitTypeDef RCC_ClkInitStruct = {0};

  RCC->CKGAENR = 0xFFFFFFFFU;
  HAL_PWREx_ConfigSupply(PWR_DIRECT_SMPS_SUPPLY);
  __HAL_PWR_VOLTAGESCALING_CONFIG(PWR_REGULATOR_VOLTAGE_SCALE0);
  while (!__HAL_PWR_GET_FLAG(PWR_FLAG_VOSRDY)) {}

  RCC_OscInitStruct.OscillatorType      = RCC_OSCILLATORTYPE_HSI;
  RCC_OscInitStruct.HSIState            = RCC_HSI_DIV1;
  RCC_OscInitStruct.HSICalibrationValue = 64;
  RCC_OscInitStruct.PLL.PLLState        = RCC_PLL_ON;
  RCC_OscInitStruct.PLL.PLLSource       = RCC_PLLSOURCE_HSI;
  RCC_OscInitStruct.PLL.PLLM            = 4;
  RCC_OscInitStruct.PLL.PLLN            = 8;
  RCC_OscInitStruct.PLL.PLLP            = 2;
  RCC_OscInitStruct.PLL.PLLQ            = 4;
  RCC_OscInitStruct.PLL.PLLR            = 2;
  RCC_OscInitStruct.PLL.PLLRGE          = RCC_PLL1VCIRANGE_3;
  RCC_OscInitStruct.PLL.PLLVCOSEL       = RCC_PLL1VCOWIDE;
  RCC_OscInitStruct.PLL.PLLFRACN        = 0;
  if (HAL_RCC_OscConfig(&RCC_OscInitStruct) != HAL_OK)
  {
    Error_Handler();
  }

  RCC_ClkInitStruct.ClockType      = RCC_CLOCKTYPE_HCLK | RCC_CLOCKTYPE_SYSCLK |
                                     RCC_CLOCKTYPE_PCLK1 | RCC_CLOCKTYPE_PCLK2 |
                                     RCC_CLOCKTYPE_D3PCLK1 | RCC_CLOCKTYPE_D1PCLK1;
  RCC_ClkInitStruct.SYSCLKSource   = RCC_SYSCLKSOURCE_PLLCLK;
  RCC_ClkInitStruct.SYSCLKDivider  = RCC_SYSCLK_DIV1;
  RCC_ClkInitStruct.AHBCLKDivider  = RCC_HCLK_DIV1;
  RCC_ClkInitStruct.APB3CLKDivider = RCC_APB3_DIV1;
  RCC_ClkInitStruct.APB1CLKDivider = RCC_APB1_DIV1;
  RCC_ClkInitStruct.APB2CLKDivider = RCC_APB2_DIV1;
  RCC_ClkInitStruct.APB4CLKDivider = RCC_APB4_DIV1;
  if (HAL_RCC_ClockConfig(&RCC_ClkInitStruct, FLASH_LATENCY_1) != HAL_OK)
  {
    Error_Handler();
  }
}

static void MX_TIM2_Init(void)
{
  htim2.Instance               = TIM2;
  htim2.Init.Prescaler         = 63;
  htim2.Init.CounterMode       = TIM_COUNTERMODE_UP;
  htim2.Init.Period            = 0xFFFFFFFFU;
  htim2.Init.ClockDivision     = TIM_CLOCKDIVISION_DIV1;
  htim2.Init.AutoReloadPreload = TIM_AUTORELOAD_PRELOAD_DISABLE;
  if (HAL_TIM_Base_Init(&htim2) != HAL_OK)
  {
    Error_Handler();
  }
}

static void MX_FDCAN1_Init(void)
{
  hfdcan1.Instance                  = FDCAN1;
  hfdcan1.Init.FrameFormat          = CAN_FD_MODE ? FDCAN_FRAME_FD_BRS : FDCAN_FRAME_CLASSIC;
  hfdcan1.Init.Mode                 = FDCAN_MODE_NORMAL;
  hfdcan1.Init.AutoRetransmission   = ENABLE;
  hfdcan1.Init.TransmitPause        = DISABLE;
  hfdcan1.Init.ProtocolException    = DISABLE;

  /* Nominal 500 kbit/s @ 32 MHz: 32e6 / (4 * (1 + 13 + 2)) = 500 kbit/s, 87.5% SP */
  hfdcan1.Init.NominalPrescaler     = 4;
  hfdcan1.Init.NominalSyncJumpWidth = 2;
  hfdcan1.Init.NominalTimeSeg1      = 13;
  hfdcan1.Init.NominalTimeSeg2      = 2;

  /* Data 2 Mbit/s @ 32 MHz: 32e6 / (1 * (1 + 11 + 4)) = 2 Mbit/s, 75.0% SP */
  hfdcan1.Init.DataPrescaler        = 1;
  hfdcan1.Init.DataSyncJumpWidth    = 4;
  hfdcan1.Init.DataTimeSeg1         = 11;
  hfdcan1.Init.DataTimeSeg2         = 4;

  hfdcan1.Init.MessageRAMOffset     = 0;
  hfdcan1.Init.StdFiltersNbr        = 2;
  hfdcan1.Init.ExtFiltersNbr        = 0;
  hfdcan1.Init.RxFifo0ElmtsNbr      = 32;
  hfdcan1.Init.RxFifo0ElmtSize      = ELEM_SIZE;
  hfdcan1.Init.RxFifo1ElmtsNbr      = 0;
  hfdcan1.Init.RxFifo1ElmtSize      = FDCAN_DATA_BYTES_8;
  hfdcan1.Init.RxBuffersNbr         = 0;
  hfdcan1.Init.RxBufferSize         = FDCAN_DATA_BYTES_8;
  hfdcan1.Init.TxEventsNbr          = 0;
  hfdcan1.Init.TxBuffersNbr         = 0;
  hfdcan1.Init.TxFifoQueueElmtsNbr  = 32;
  hfdcan1.Init.TxFifoQueueMode      = FDCAN_TX_FIFO_OPERATION;
  hfdcan1.Init.TxElmtSize           = ELEM_SIZE;

  if (HAL_FDCAN_Init(&hfdcan1) != HAL_OK)
  {
    printf("ERR: HAL_FDCAN_Init failed\r\n");
    Error_Handler();
  }
}

void Error_Handler(void)
{
  BSP_LED_On(LED_RED);
  __disable_irq();
  while (1) {}
}
