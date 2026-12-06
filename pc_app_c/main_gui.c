#include <windows.h>
#include <commctrl.h>
#include <shellapi.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>

#include "protocol.h"
#include "uart_win32.h"
#include "sync_client.h"

#define WM_APP_UART_LINE    (WM_APP + 1)
#define WM_APP_UART_DISC    (WM_APP + 2)
#define WM_APP_SYNC_UPDATE  (WM_APP + 3)

#define TIMER_MAIN_TICK     101

/* Control IDs */
#define IDC_COM_COMBO       1001
#define IDC_BTN_SCAN        1002
#define IDC_BTN_CONNECT     1003
#define IDC_CHK_SIM         1004
#define IDC_LBL_CONN_ST     1005

#define IDC_LBL_S1_VAL      1010
#define IDC_LBL_S1_RAW      1011
#define IDC_LBL_S2_TEMP     1012
#define IDC_LBL_S2_AUX      1013
#define IDC_LBL_MCU_CFG     1014
#define IDC_LBL_COUNTERS    1015

#define IDC_EDT_PERIOD      1020
#define IDC_EDT_ADV         1021
#define IDC_CMB_FILTER      1022
#define IDC_CHK_S1_EN       1023
#define IDC_CHK_S2_EN       1024
#define IDC_BTN_SEND_CFG    1025
#define IDC_BTN_GET_CFG     1026
#define IDC_LBL_CFG_ACK     1027

#define IDC_EDT_URL         1030
#define IDC_EDT_APIKEY      1031
#define IDC_BTN_SYNC_NOW    1032
#define IDC_BTN_QUERY_DB    1033
#define IDC_BTN_OPEN_WEB    1034
#define IDC_LBL_SYNC_ST     1035

#define IDC_EDT_LOG         1040
#define IDC_BTN_CLEAR_LOG   1041

static HWND          g_hwnd = NULL;
static HFONT         g_font = NULL;
static HFONT         g_font_bold = NULL;
static uart_ctx_t    g_uart;
static sync_config_t g_sync_cfg;

/* Trang thai ket noi & mo phong */
static bool          g_sim_mode = false;
static bool          g_want_reconnect = false;
static char          g_last_com[16] = "";
static int           g_reconnect_countdown = 0;

/* Bo dem thong ke */
static uint32_t      g_rx_ok = 0;
static uint32_t      g_rx_crc_err = 0;
static uint32_t      g_sim_seq = 0;
static uint32_t      g_sim_ms_acc = 0;

/* Trang thai cau hinh & ACK retry */
static uint16_t      g_sim_period_ms = 1000;
static uint16_t      g_sim_adv_ms    = 1000;
static uint8_t       g_sim_filt      = 1;
static uint8_t       g_sim_mask      = 3;

static bool          g_ack_waiting   = false;
static int           g_ack_retries   = 0;
static uint32_t      g_ack_timer_s   = 0;
static uint16_t      g_pending_period = 1000;
static uint16_t      g_pending_adv    = 1000;
static uint8_t       g_pending_filt   = 1;
static uint8_t       g_pending_mask   = 3;

static void append_log(const char *tag, const char *msg)
{
  HWND hLog = GetDlgItem(g_hwnd, IDC_EDT_LOG);
  if (!hLog) return;

  SYSTEMTIME st;
  GetLocalTime(&st);

  char line[700];
  snprintf(line, sizeof(line), "[%02u:%02u:%02u] [%s] %s\r\n",
           st.wHour, st.wMinute, st.wSecond, tag, msg);

  int len = GetWindowTextLengthA(hLog);
  if (len > 24000) {
    SetWindowTextA(hLog, "");
    len = 0;
  }
  SendMessageA(hLog, EM_SETSEL, (WPARAM)len, (LPARAM)len);
  SendMessageA(hLog, EM_REPLACESEL, FALSE, (LPARAM)line);
}

static void refresh_com_ports(void)
{
  HWND hCombo = GetDlgItem(g_hwnd, IDC_COM_COMBO);
  char prev[16] = "";
  GetWindowTextA(hCombo, prev, sizeof(prev));
  SendMessageA(hCombo, CB_RESETCONTENT, 0, 0);

  char ports[32][16];
  int n = uart_list_ports(ports, 32);
  int sel_idx = 0;
  for (int i = 0; i < n; i++) {
    SendMessageA(hCombo, CB_ADDSTRING, 0, (LPARAM)ports[i]);
    if (strcmp(ports[i], prev) == 0) sel_idx = i;
  }
  if (n > 0) {
    SendMessageA(hCombo, CB_SETCURSEL, (WPARAM)sel_idx, 0);
  }
}

static void update_sync_labels(void)
{
  sync_stats_t st;
  sync_client_get_stats(&st);

  char buf[220];
  snprintf(buf, sizeof(buf),
           "Trang thai DB: %s | Da dong bo: %lu | Hang doi cho: %lu | Retry: %lu",
           st.server_online ? "ONLINE (OK)" : "OFFLINE (Retry...)",
           (unsigned long)st.synced_count,
           (unsigned long)st.pending_count,
           (unsigned long)st.retry_count);
  SetDlgItemTextA(g_hwnd, IDC_LBL_SYNC_ST, buf);

  char cnt_buf[160];
  snprintf(cnt_buf, sizeof(cnt_buf),
           "RX Hop le: %lu  |  Loi CRC/Frame: %lu  |  DB Pending: %lu",
           (unsigned long)g_rx_ok,
           (unsigned long)g_rx_crc_err,
           (unsigned long)st.pending_count);
  SetDlgItemTextA(g_hwnd, IDC_LBL_COUNTERS, cnt_buf);
}

static const char *filter_label(uint8_t f)
{
  switch (f) {
    case 1: return "Moving Avg (5)";
    case 2: return "Median (5)";
    case 3: return "EMA (a=0.3)";
    default: return "Raw";
  }
}

static const char *s2_err_label(uint8_t err)
{
  switch (err) {
    case 0: return "OK";
    case 1: return "OPEN TC";
    case 2: return "SHORT GND";
    case 3: return "SHORT VCC";
    case 4: return "SPI ERR";
    case 5: return "FRAME ERR";
    case 6: return "DISABLED";
    case 7: return "TIMEOUT";
    case 8: return "CHECKSUM";
    default: return "ERR";
  }
}

static void apply_data_to_ui(const proto_data_t *d)
{
  char buf[160];
  g_rx_ok++;

  if ((d->mask & 0x01U) == 0U) {
    SetDlgItemTextA(g_hwnd, IDC_LBL_S1_VAL, "BH1750 (I2C): TAT");
    SetDlgItemTextA(g_hwnd, IDC_LBL_S1_RAW, "Raw: --- lux  |  Trang thai: Disabled");
  } else if (d->s1_ok) {
    snprintf(buf, sizeof(buf), "BH1750 (I2C): %u lux", (unsigned int)d->lux);
    SetDlgItemTextA(g_hwnd, IDC_LBL_S1_VAL, buf);
    snprintf(buf, sizeof(buf), "Raw: %u lux  |  Bo loc: %s  |  OK",
             (unsigned int)d->lux_raw, filter_label(d->filt));
    SetDlgItemTextA(g_hwnd, IDC_LBL_S1_RAW, buf);
  } else if (d->s1_st == 2U) {
    SetDlgItemTextA(g_hwnd, IDC_LBL_S1_VAL, "BH1750 (I2C): BAO HOA (SATURATED)");
    snprintf(buf, sizeof(buf), "Raw: %u lux  |  s1_st=%u",
             (unsigned int)d->lux_raw, (unsigned int)d->s1_st);
    SetDlgItemTextA(g_hwnd, IDC_LBL_S1_RAW, buf);
  } else {
    SetDlgItemTextA(g_hwnd, IDC_LBL_S1_VAL, "BH1750 (I2C): LOI I2C");
    snprintf(buf, sizeof(buf), "Raw: %u lux  |  s1_st=%u",
             (unsigned int)d->lux_raw, (unsigned int)d->s1_st);
    SetDlgItemTextA(g_hwnd, IDC_LBL_S1_RAW, buf);
  }

  double tc = (double)d->temp_x100 / 100.0;
  double amb_c = (double)d->amb_x100 / 100.0;
  if ((d->mask & 0x02U) == 0U) {
    SetDlgItemTextA(g_hwnd, IDC_LBL_S2_TEMP, "Cam bien 2: TAT");
    SetDlgItemTextA(g_hwnd, IDC_LBL_S2_AUX,  "Gia tri phu: ---");
  } else if (d->s2_mode == 2U) {
    if (d->s2_ok) {
      snprintf(buf, sizeof(buf), "MAX31855K (SPI): %.2f C (OK)", tc);
    } else {
      snprintf(buf, sizeof(buf), "MAX31855K (SPI): LOI (%s)", s2_err_label(d->s2_err));
    }
    SetDlgItemTextA(g_hwnd, IDC_LBL_S2_TEMP, buf);
    if (d->s2_err != 4U && d->s2_err != 5U) {
      snprintf(buf, sizeof(buf), "Nhiet do moi truong (CJ): %.2f C", amb_c);
    } else {
      snprintf(buf, sizeof(buf), "Kiem tra day SPI (PC01/PD02/PD03, 3.3V)");
    }
    SetDlgItemTextA(g_hwnd, IDC_LBL_S2_AUX, buf);
  } else if (d->s2_mode == 3U) {
    snprintf(buf, sizeof(buf), "MAX6675 (SPI): %.2f C (%s)", tc, s2_err_label(d->s2_err));
    SetDlgItemTextA(g_hwnd, IDC_LBL_S2_TEMP, buf);
    snprintf(buf, sizeof(buf), "Trang thai Type-K: %s", s2_err_label(d->s2_err));
    SetDlgItemTextA(g_hwnd, IDC_LBL_S2_AUX, buf);
  } else if (d->s2_mode == 1U) {
    snprintf(buf, sizeof(buf), "DHT22 (1-Wire): %.2f C (%s)", tc, d->s2_ok ? "OK" : "ERR");
    SetDlgItemTextA(g_hwnd, IDC_LBL_S2_TEMP, buf);
    snprintf(buf, sizeof(buf), "Do am: %.2f %%RH", (double)d->s2_aux / 100.0);
    SetDlgItemTextA(g_hwnd, IDC_LBL_S2_AUX, buf);
  } else {
    snprintf(buf, sizeof(buf), "EFR32 Die Temp (EMU): %.2f C (%s)", tc, d->s2_ok ? "OK" : "ERR");
    SetDlgItemTextA(g_hwnd, IDC_LBL_S2_TEMP, buf);
    snprintf(buf, sizeof(buf), "IADC0 AVDD: %u mV", (unsigned int)d->s2_aux);
    SetDlgItemTextA(g_hwnd, IDC_LBL_S2_AUX, buf);
  }

  snprintf(buf, sizeof(buf),
           "Seq #%lu | T_mau: %u ms | BLE ADV: %u ms | Loc: %s | Mask: 0x%02X",
           (unsigned long)d->seq,
           (unsigned int)d->period_ms,
           (unsigned int)d->adv_ms,
           filter_label(d->filt),
           (unsigned int)d->mask);
  SetDlgItemTextA(g_hwnd, IDC_LBL_MCU_CFG, buf);

  sync_client_enqueue_reading(d);
  update_sync_labels();
}

static void sync_controls_from_cfg(uint16_t period_ms, uint16_t adv_ms, uint8_t filt, uint8_t mask)
{
  char tmp[32];
  snprintf(tmp, sizeof(tmp), "%u", (unsigned int)period_ms);
  SetDlgItemTextA(g_hwnd, IDC_EDT_PERIOD, tmp);
  snprintf(tmp, sizeof(tmp), "%u", (unsigned int)adv_ms);
  SetDlgItemTextA(g_hwnd, IDC_EDT_ADV, tmp);
  SendDlgItemMessageA(g_hwnd, IDC_CMB_FILTER, CB_SETCURSEL, (WPARAM)(filt <= 3 ? filt : 0), 0);
  CheckDlgButton(g_hwnd, IDC_CHK_S1_EN, (mask & 0x01U) ? BST_CHECKED : BST_UNCHECKED);
  CheckDlgButton(g_hwnd, IDC_CHK_S2_EN, (mask & 0x02U) ? BST_CHECKED : BST_UNCHECKED);
}

static void handle_frame_line(const char *line)
{
  proto_msg_t msg;
  proto_parse_result_t res = proto_parse_line(line, &msg);

  if (res == PROTO_MSG_DATA) {
    apply_data_to_ui(&msg.data);
  } else if (res == PROTO_MSG_ACK) {
    g_ack_waiting = false;
    g_ack_retries = 0;
    sync_controls_from_cfg(msg.ack.period_ms, msg.ack.adv_ms, msg.ack.filt, msg.ack.mask);

    char buf[160];
    snprintf(buf, sizeof(buf),
             "ACK OK -> period=%ums, adv=%ums, filt=%u, mask=0x%02X",
             (unsigned int)msg.ack.period_ms,
             (unsigned int)msg.ack.adv_ms,
             (unsigned int)msg.ack.filt,
             (unsigned int)msg.ack.mask);
    SetDlgItemTextA(g_hwnd, IDC_LBL_CFG_ACK, buf);
    append_log("MCU ACK", line);

    sync_client_post_config_log(msg.ack.period_ms, msg.ack.adv_ms, msg.ack.filt, msg.ack.mask, true);
  } else if (res == PROTO_MSG_ERR) {
    append_log("MCU ERR", line);
    SetDlgItemTextA(g_hwnd, IDC_LBL_CFG_ACK, msg.err.code);
  } else if (res == PROTO_ERR_CRC) {
    g_rx_crc_err++;
    append_log("CRC FAIL", line);
    update_sync_labels();
  } else {
    g_rx_crc_err++;
    append_log("BAD FRAME", line);
    update_sync_labels();
  }
}

static void send_cfg_command(bool is_retry)
{
  if (!is_retry) {
    char pbuf[32], abuf[32];
    GetDlgItemTextA(g_hwnd, IDC_EDT_PERIOD, pbuf, sizeof(pbuf));
    GetDlgItemTextA(g_hwnd, IDC_EDT_ADV, abuf, sizeof(abuf));

    long p = strtol(pbuf, NULL, 10);
    long a = strtol(abuf, NULL, 10);
    if (p < 200) p = 200;
    if (p > 10000) p = 10000;
    if (a < 100) a = 100;
    if (a > 10000) a = 10000;

    int f = (int)SendDlgItemMessageA(g_hwnd, IDC_CMB_FILTER, CB_GETCURSEL, 0, 0);
    if (f < 0 || f > 3) f = 0;

    uint8_t mask = 0;
    if (IsDlgButtonChecked(g_hwnd, IDC_CHK_S1_EN) == BST_CHECKED) mask |= 0x01U;
    if (IsDlgButtonChecked(g_hwnd, IDC_CHK_S2_EN) == BST_CHECKED) mask |= 0x02U;
    if (mask == 0U) mask = 0x01U;

    g_pending_period = (uint16_t)p;
    g_pending_adv    = (uint16_t)a;
    g_pending_filt   = (uint8_t)f;
    g_pending_mask   = mask;
    g_ack_retries    = 0;
  }

  if (g_sim_mode) {
    g_sim_period_ms = g_pending_period;
    g_sim_adv_ms    = g_pending_adv;
    g_sim_filt      = g_pending_filt;
    g_sim_mask      = g_pending_mask;
    char ack_line[160];
    char body[128];
    snprintf(body, sizeof(body), "ACK,period=%u,adv=%u,filt=%u,mask=%u,s2_mode=2",
             (unsigned int)g_sim_period_ms, (unsigned int)g_sim_adv_ms,
             (unsigned int)g_sim_filt, (unsigned int)g_sim_mask);
    uint16_t crc = proto_crc16_ccitt((const uint8_t *)body, strlen(body));
    snprintf(ack_line, sizeof(ack_line), "$%s*%04X", body, (unsigned int)crc);
    append_log("TX SIM", body);
    handle_frame_line(ack_line);
    return;
  }

  if (!g_uart.connected) {
    MessageBoxA(g_hwnd, "Chua ket noi cong COM (hoac bat Che do Mo phong de test).", "Thong bao", MB_ICONWARNING);
    return;
  }

  char cmd[180];
  proto_build_cfg(cmd, sizeof(cmd), g_pending_period, g_pending_adv, g_pending_filt, g_pending_mask);
  if (uart_write_str(&g_uart, cmd)) {
    g_ack_waiting = true;
    g_ack_timer_s = 0;
    SetDlgItemTextA(g_hwnd, IDC_LBL_CFG_ACK, "Dang cho ACK tu EFR32...");
    append_log("TX CFG", cmd);
  } else {
    append_log("TX ERR", "Ghi UART that bai");
  }
}

static void toggle_uart_connection(void)
{
  if (g_uart.connected) {
    g_want_reconnect = false;
    uart_close(&g_uart);
    SetDlgItemTextA(g_hwnd, IDC_BTN_CONNECT, "Ket noi");
    SetDlgItemTextA(g_hwnd, IDC_LBL_CONN_ST, "Trang thai: Da ngat ket noi");
    append_log("UART", "Da dong cong COM");
    return;
  }

  char com[16] = "";
  GetDlgItemTextA(g_hwnd, IDC_COM_COMBO, com, sizeof(com));
  if (strlen(com) == 0) {
    MessageBoxA(g_hwnd, "Khong tim thay cong COM nao!", "Loi", MB_ICONERROR);
    return;
  }

  if (uart_open(&g_uart, com, 115200, g_hwnd, WM_APP_UART_LINE, WM_APP_UART_DISC)) {
    snprintf(g_last_com, sizeof(g_last_com), "%s", com);
    g_want_reconnect = true;
    SetDlgItemTextA(g_hwnd, IDC_BTN_CONNECT, "Ngat ket noi");
    char st[64];
    snprintf(st, sizeof(st), "Trang thai: Da ket noi %s (115200 8N1)", com);
    SetDlgItemTextA(g_hwnd, IDC_LBL_CONN_ST, st);
    append_log("UART", st);

    char getcfg[64];
    proto_build_getcfg(getcfg, sizeof(getcfg));
    uart_write_str(&g_uart, getcfg);
  } else {
    MessageBoxA(g_hwnd, "Khong mo duoc cong COM. Kiem tra lai cap USB hoac Simplicity Console dang chiem cong!", "Loi UART", MB_ICONERROR);
  }
}

static void run_simulation_step(void)
{
  g_sim_ms_acc += 500;
  if (g_sim_ms_acc < g_sim_period_ms) return;
  g_sim_ms_acc = 0;
  g_sim_seq++;

  uint16_t raw = (uint16_t)(350 + (int)(80.0 * sin((double)g_sim_seq * 0.35)) + (int)((rand() % 11) - 5));
  uint16_t filt = (g_sim_filt == 0) ? raw : (uint16_t)(350 + (int)(75.0 * sin((double)g_sim_seq * 0.35)));
  int32_t temp_x100 = 3250 + (int32_t)(450.0 * cos((double)g_sim_seq * 0.2));
  int32_t amb_x100  = 2850 + (int32_t)(30.0 * sin((double)g_sim_seq * 0.15));
  uint16_t s2_aux   = (uint16_t)(int16_t)amb_x100;

  char body[240];
  snprintf(body, sizeof(body),
           "DATA,seq=%lu,lux=%u,lux_raw=%u,s1_ok=1,s1_st=0,"
           "temp=%ld,amb=%ld,s2_aux=%u,s2_ok=1,s2_mode=2,s2_err=0,"
           "period=%u,adv=%u,filt=%u,mask=%u",
           (unsigned long)g_sim_seq,
           (unsigned int)filt, (unsigned int)raw,
           (long)temp_x100, (long)amb_x100, (unsigned int)s2_aux,
           (unsigned int)g_sim_period_ms, (unsigned int)g_sim_adv_ms,
           (unsigned int)g_sim_filt, (unsigned int)g_sim_mask);

  uint16_t crc = proto_crc16_ccitt((const uint8_t *)body, strlen(body));
  char line[280];
  snprintf(line, sizeof(line), "$%s*%04X", body, (unsigned int)crc);
  handle_frame_line(line);
}

static HWND add_ctrl(const char *cls, const char *txt, DWORD style,
                     int x, int y, int w, int h, int id)
{
  HWND c = CreateWindowExA(0, cls, txt, WS_CHILD | WS_VISIBLE | style,
                           x, y, w, h, g_hwnd, (HMENU)(INT_PTR)id, GetModuleHandleA(NULL), NULL);
  SendMessageA(c, WM_SETFONT, (WPARAM)g_font, TRUE);
  return c;
}

static void create_ui_controls(HWND hwnd)
{
  g_hwnd = hwnd;
  g_font = CreateFontA(15, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
                       DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                       CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_SWISS, "Segoe UI");
  g_font_bold = CreateFontA(16, 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE,
                            DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                            CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_SWISS, "Segoe UI");

  /* 1. Nhom ket noi UART */
  add_ctrl("BUTTON", "1. Ket noi UART (EFR32xG21 VCOM - 115200 8N1)", BS_GROUPBOX, 12, 10, 810, 68, 0);
  add_ctrl("STATIC", "Cong COM:", 0, 26, 38, 70, 20, 0);
  add_ctrl("COMBOBOX", "", CBS_DROPDOWNLIST | WS_VSCROLL, 98, 35, 95, 160, IDC_COM_COMBO);
  add_ctrl("BUTTON", "Quet COM", 0, 200, 34, 85, 26, IDC_BTN_SCAN);
  add_ctrl("BUTTON", "Ket noi", 0, 292, 34, 100, 26, IDC_BTN_CONNECT);
  add_ctrl("BUTTON", "Mo phong (Khong can Kit)", BS_AUTOCHECKBOX, 408, 37, 175, 20, IDC_CHK_SIM);
  add_ctrl("STATIC", "Trang thai: Chua ket noi", 0, 590, 38, 222, 20, IDC_LBL_CONN_ST);

  /* 2. Nhom du lieu cam bien Realtime */
  add_ctrl("BUTTON", "2. Du lieu Cam bien Thoi gian thuc", BS_GROUPBOX, 12, 86, 400, 175, 0);
  HWND hS1 = add_ctrl("STATIC", "BH1750 (I2C): --- lux", 0, 26, 112, 370, 22, IDC_LBL_S1_VAL);
  SendMessageA(hS1, WM_SETFONT, (WPARAM)g_font_bold, TRUE);
  add_ctrl("STATIC", "Raw: --- lux  |  Bo loc: ---", 0, 26, 136, 370, 20, IDC_LBL_S1_RAW);

  HWND hS2 = add_ctrl("STATIC", "Cam bien 2: --- C", 0, 26, 166, 370, 22, IDC_LBL_S2_TEMP);
  SendMessageA(hS2, WM_SETFONT, (WPARAM)g_font_bold, TRUE);
  add_ctrl("STATIC", "Gia tri phu: ---", 0, 26, 190, 370, 20, IDC_LBL_S2_AUX);
  add_ctrl("STATIC", "Seq #0 | T_mau: --- | BLE ADV: ---", 0, 26, 216, 375, 20, IDC_LBL_MCU_CFG);
  add_ctrl("STATIC", "RX Hop le: 0  |  Loi CRC: 0  |  DB Pending: 0", 0, 26, 238, 375, 18, IDC_LBL_COUNTERS);

  /* 3. Nhom cau hinh 2 chieu PC <-> MCU */
  add_ctrl("BUTTON", "3. Cau hinh He thong (UART 2 chieu + ACK)", BS_GROUPBOX, 422, 86, 400, 175, 0);
  add_ctrl("STATIC", "Chu ky lay mau (ms):", 0, 438, 114, 135, 20, 0);
  add_ctrl("EDIT", "1000", WS_BORDER | ES_NUMBER, 580, 111, 75, 22, IDC_EDT_PERIOD);
  add_ctrl("STATIC", "(200-10000)", 0, 665, 114, 90, 20, 0);

  add_ctrl("STATIC", "Chu ky BLE ADV (ms):", 0, 438, 142, 135, 20, 0);
  add_ctrl("EDIT", "1000", WS_BORDER | ES_NUMBER, 580, 139, 75, 22, IDC_EDT_ADV);
  add_ctrl("STATIC", "(100-10000)", 0, 665, 142, 90, 20, 0);

  add_ctrl("STATIC", "Bo loc du lieu:", 0, 438, 170, 135, 20, 0);
  HWND hFilt = add_ctrl("COMBOBOX", "", CBS_DROPDOWNLIST, 580, 167, 170, 130, IDC_CMB_FILTER);
  SendMessageA(hFilt, CB_ADDSTRING, 0, (LPARAM)"0 - Raw (Khong loc)");
  SendMessageA(hFilt, CB_ADDSTRING, 0, (LPARAM)"1 - Moving Avg (5 mau)");
  SendMessageA(hFilt, CB_ADDSTRING, 0, (LPARAM)"2 - Median Filter (5)");
  SendMessageA(hFilt, CB_ADDSTRING, 0, (LPARAM)"3 - EMA (alpha=0.3)");
  SendMessageA(hFilt, CB_SETCURSEL, 1, 0);

  add_ctrl("BUTTON", "Bat BH1750 (I2C)", BS_AUTOCHECKBOX, 438, 198, 140, 20, IDC_CHK_S1_EN);
  add_ctrl("BUTTON", "Bat MAX31855 (SPI)", BS_AUTOCHECKBOX, 590, 198, 150, 20, IDC_CHK_S2_EN);
  CheckDlgButton(g_hwnd, IDC_CHK_S1_EN, BST_CHECKED);
  CheckDlgButton(g_hwnd, IDC_CHK_S2_EN, BST_CHECKED);

  add_ctrl("BUTTON", "Gui Cau hinh ($CFG)", 0, 438, 224, 150, 28, IDC_BTN_SEND_CFG);
  add_ctrl("BUTTON", "Doc tu MCU ($GETCFG)", 0, 596, 224, 155, 28, IDC_BTN_GET_CFG);
  add_ctrl("STATIC", "ACK: San sang", 0, 438, 255, 370, 0, IDC_LBL_CFG_ACK);

  /* 4. Nhom Co so du lieu & Cloud Sync (F4) */
  add_ctrl("BUTTON", "4. Co so Du lieu Online & Hang doi Retry (Muc F4 + Phan tich)", BS_GROUPBOX, 12, 268, 810, 92, 0);
  add_ctrl("STATIC", "Server URL:", 0, 26, 294, 72, 20, 0);
  add_ctrl("EDIT", g_sync_cfg.server_url, WS_BORDER | ES_AUTOHSCROLL, 100, 291, 225, 22, IDC_EDT_URL);
  add_ctrl("STATIC", "API Key:", 0, 335, 294, 55, 20, 0);
  add_ctrl("EDIT", g_sync_cfg.api_key, WS_BORDER | ES_AUTOHSCROLL, 392, 291, 150, 22, IDC_EDT_APIKEY);

  add_ctrl("BUTTON", "Dong bo ngay", 0, 552, 289, 90, 26, IDC_BTN_SYNC_NOW);
  add_ctrl("BUTTON", "Truy van DB", 0, 646, 289, 84, 26, IDC_BTN_QUERY_DB);
  add_ctrl("BUTTON", "Dashboard", 0, 734, 289, 78, 26, IDC_BTN_OPEN_WEB);
  add_ctrl("STATIC", "Trang thai DB: Dang khoi tao...", 0, 26, 326, 780, 22, IDC_LBL_SYNC_ST);

  /* 5. Nhat ky khung tin */
  add_ctrl("BUTTON", "5. Nhat ky Giao tiep & Xu ly Loi", BS_GROUPBOX, 12, 368, 810, 208, 0);
  add_ctrl("EDIT", "", WS_BORDER | WS_VSCROLL | ES_MULTILINE | ES_AUTOVSCROLL | ES_READONLY,
           24, 390, 786, 150, IDC_EDT_LOG);
  add_ctrl("BUTTON", "Xoa Log", 0, 720, 545, 90, 24, IDC_BTN_CLEAR_LOG);
}

static LRESULT CALLBACK wnd_proc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam)
{
  switch (msg) {
    case WM_CREATE:
      uart_ctx_init(&g_uart);
      sync_load_config("config.ini", &g_sync_cfg);
      create_ui_controls(hwnd);
      refresh_com_ports();
      sync_client_start(&g_sync_cfg, hwnd, WM_APP_SYNC_UPDATE);
      update_sync_labels();
      SetTimer(hwnd, TIMER_MAIN_TICK, 500, NULL);
      append_log("SYSTEM", "Khoi dong PC App C thanh cong. Chon COM hoac bat Mo phong.");
      return 0;

    case WM_COMMAND: {
      int id = LOWORD(wParam);
      if (id == IDC_BTN_SCAN) {
        refresh_com_ports();
        append_log("UART", "Da quet lai danh sach cong COM.");
      } else if (id == IDC_BTN_CONNECT) {
        toggle_uart_connection();
      } else if (id == IDC_CHK_SIM) {
        g_sim_mode = (IsDlgButtonChecked(hwnd, IDC_CHK_SIM) == BST_CHECKED);
        append_log("SIM", g_sim_mode ? "Da BAT che do mo phong du lieu." : "Da TAT che do mo phong.");
      } else if (id == IDC_BTN_SEND_CFG) {
        send_cfg_command(false);
      } else if (id == IDC_BTN_GET_CFG) {
        if (g_sim_mode) {
          sync_controls_from_cfg(g_sim_period_ms, g_sim_adv_ms, g_sim_filt, g_sim_mask);
          append_log("SIM", "Da doc cau hinh mo phong.");
        } else if (g_uart.connected) {
          char cmd[64];
          proto_build_getcfg(cmd, sizeof(cmd));
          uart_write_str(&g_uart, cmd);
          append_log("TX GETCFG", cmd);
        } else {
          MessageBoxA(hwnd, "Chua ket noi cong COM!", "Thong bao", MB_ICONWARNING);
        }
      } else if (id == IDC_BTN_SYNC_NOW) {
        GetDlgItemTextA(hwnd, IDC_EDT_URL, g_sync_cfg.server_url, sizeof(g_sync_cfg.server_url));
        GetDlgItemTextA(hwnd, IDC_EDT_APIKEY, g_sync_cfg.api_key, sizeof(g_sync_cfg.api_key));
        sync_client_update_config(&g_sync_cfg);
        sync_client_trigger_now();
        append_log("DB SYNC", "Kich hoat dong bo hang doi len Server.");
      } else if (id == IDC_BTN_QUERY_DB) {
        GetDlgItemTextA(hwnd, IDC_EDT_URL, g_sync_cfg.server_url, sizeof(g_sync_cfg.server_url));
        GetDlgItemTextA(hwnd, IDC_EDT_APIKEY, g_sync_cfg.api_key, sizeof(g_sync_cfg.api_key));
        sync_client_update_config(&g_sync_cfg);
        char resp[2048] = { 0 };
        if (sync_client_query_analytics(resp, sizeof(resp))) {
          append_log("DB ANALYTICS", resp);
        } else {
          append_log("DB ANALYTICS", "Khong ket noi duoc toi Server API!");
        }
      } else if (id == IDC_BTN_OPEN_WEB) {
        char url[256];
        GetDlgItemTextA(hwnd, IDC_EDT_URL, url, sizeof(url));
        ShellExecuteA(NULL, "open", url, NULL, NULL, SW_SHOWNORMAL);
      } else if (id == IDC_BTN_CLEAR_LOG) {
        SetDlgItemTextA(hwnd, IDC_EDT_LOG, "");
      }
      return 0;
    }

    case WM_TIMER:
      if (wParam == TIMER_MAIN_TICK) {
        if (g_sim_mode) {
          run_simulation_step();
        }

        /* Xu ly ACK timeout & tu dong gui lai toi da 2 lan */
        if (g_ack_waiting) {
          g_ack_timer_s++;
          if (g_ack_timer_s >= 4) { /* 4 * 500ms = 2 giay */
            if (g_ack_retries < 2) {
              g_ack_retries++;
              append_log("CFG RETRY", "Khong thay ACK, dang gui lai $CFG...");
              send_cfg_command(true);
            } else {
              g_ack_waiting = false;
              append_log("CFG TIMEOUT", "MCU khong phan hoi ACK sau 3 lan gui!");
              sync_client_post_config_log(g_pending_period, g_pending_adv, g_pending_filt, g_pending_mask, false);
            }
          }
        }

        /* Tu dong ket noi lai neu mat ket noi COM bat ngo */
        if (g_want_reconnect && !g_uart.connected && !g_sim_mode && strlen(g_last_com) > 0) {
          g_reconnect_countdown++;
          if (g_reconnect_countdown >= 6) { /* moi 3 giay */
            g_reconnect_countdown = 0;
            if (uart_open(&g_uart, g_last_com, 115200, hwnd, WM_APP_UART_LINE, WM_APP_UART_DISC)) {
              char st[64];
              snprintf(st, sizeof(st), "Trang thai: Da ket noi lai %s", g_last_com);
              SetDlgItemTextA(hwnd, IDC_LBL_CONN_ST, st);
              SetDlgItemTextA(hwnd, IDC_BTN_CONNECT, "Ngat ket noi");
              append_log("UART RECOVER", st);
            }
          }
        }
      }
      return 0;

    case WM_APP_UART_LINE: {
      char *line = (char *)lParam;
      if (line) {
        handle_frame_line(line);
        free(line);
      }
      return 0;
    }

    case WM_APP_UART_DISC:
      uart_close(&g_uart);
      SetDlgItemTextA(hwnd, IDC_BTN_CONNECT, "Ket noi");
      SetDlgItemTextA(hwnd, IDC_LBL_CONN_ST, "Trang thai: Mat ket noi! Dang thu lai...");
      append_log("UART WARN", "Mat ket noi cong COM! He thong se tu dong thu ket noi lai moi 3s.");
      return 0;

    case WM_APP_SYNC_UPDATE:
      update_sync_labels();
      return 0;

    case WM_DESTROY:
      KillTimer(hwnd, TIMER_MAIN_TICK);
      sync_client_stop();
      uart_ctx_destroy(&g_uart);
      if (g_font) DeleteObject(g_font);
      if (g_font_bold) DeleteObject(g_font_bold);
      PostQuitMessage(0);
      return 0;
  }
  return DefWindowProcA(hwnd, msg, wParam, lParam);
}

int WINAPI WinMain(HINSTANCE hInst, HINSTANCE hPrev, LPSTR lpCmd, int nShow)
{
  (void)hPrev;
  (void)lpCmd;

  INITCOMMONCONTROLSEX icc = { sizeof(icc), ICC_STANDARD_CLASSES };
  InitCommonControlsEx(&icc);

  WNDCLASSEXA wc = { 0 };
  wc.cbSize        = sizeof(wc);
  wc.lpfnWndProc   = wnd_proc;
  wc.hInstance     = hInst;
  wc.hCursor       = LoadCursorA(NULL, IDC_ARROW);
  wc.hbrBackground = (HBRUSH)(COLOR_BTNFACE + 1);
  wc.lpszClassName = "DoAn2026_IoT_Monitor_C";
  RegisterClassExA(&wc);

  HWND hwnd = CreateWindowExA(0,
                              wc.lpszClassName,
                              "Do An IoT 2026 - EFR32xG21 (BH1750 I2C + MAX31855K SPI) PC Monitor",
                              WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX,
                              CW_USEDEFAULT, CW_USEDEFAULT, 850, 625,
                              NULL, NULL, hInst, NULL);
  ShowWindow(hwnd, nShow);
  UpdateWindow(hwnd);

  MSG msg;
  while (GetMessageA(&msg, NULL, 0, 0) > 0) {
    TranslateMessage(&msg);
    DispatchMessageA(&msg);
  }
  return (int)msg.wParam;
}
