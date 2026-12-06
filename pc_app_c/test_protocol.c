#include <stdio.h>
#include <assert.h>
#include <string.h>
#include "protocol.h"

int main(void)
{
  char buf[256];
  proto_msg_t msg;

  /* 1. Kiem tra tao khung CFG */
  int n = proto_build_cfg(buf, sizeof(buf), 500, 800, 2, 3);
  assert(n > 0);
  printf("CFG frame: %s", buf);

  /* 2. Kiem tra khung DATA hop le cho BH1750 + MAX31855K */
  const char *body = "DATA,seq=42,lux=385,lux_raw=392,s1_ok=1,s1_st=0,temp=3425,amb=2812,s2_aux=2812,s2_ok=1,s2_mode=2,s2_err=0,period=1000,adv=200,filt=1,mask=3";
  uint16_t crc = proto_crc16_ccitt((const uint8_t *)body, strlen(body));
  snprintf(buf, sizeof(buf), "$%s*%04X\r\n", body, (unsigned int)crc);

  assert(proto_parse_line(buf, &msg) == PROTO_MSG_DATA);
  assert(msg.data.seq == 42);
  assert(msg.data.lux == 385);
  assert(msg.data.lux_raw == 392);
  assert(msg.data.s1_ok == 1);
  assert(msg.data.temp_x100 == 3425);
  assert(msg.data.amb_x100 == 2812);
  assert(msg.data.s2_mode == 2);
  assert(msg.data.s2_err == 0);
  assert(msg.data.period_ms == 1000);

  /* 3. Kiem tra khung nhiet do am & bao loi Open Thermocouple (s2_err=1) */
  const char *fault_body = "DATA,seq=43,lux=120,lux_raw=122,s1_ok=1,s1_st=0,temp=-1525,amb=2750,s2_aux=2750,s2_ok=0,s2_mode=2,s2_err=1,period=1000,adv=200,filt=1,mask=3";
  crc = proto_crc16_ccitt((const uint8_t *)fault_body, strlen(fault_body));
  snprintf(buf, sizeof(buf), "$%s*%04X\r\n", fault_body, (unsigned int)crc);

  assert(proto_parse_line(buf, &msg) == PROTO_MSG_DATA);
  assert(msg.data.temp_x100 == -1525);
  assert(msg.data.amb_x100 == 2750);
  assert(msg.data.s2_ok == 0);
  assert(msg.data.s2_err == 1);

  /* 4. Kiem tra tu choi khung sai CRC */
  buf[10] = (buf[10] == '0') ? '1' : '0';
  assert(proto_parse_line(buf, &msg) == PROTO_ERR_CRC);

  /* 5. Kiem tra khung ACK */
  const char *ack_body = "ACK,period=500,adv=800,filt=2,mask=3,s2_mode=2";
  crc = proto_crc16_ccitt((const uint8_t *)ack_body, strlen(ack_body));
  snprintf(buf, sizeof(buf), "$%s*%04X\r\n", ack_body, (unsigned int)crc);
  assert(proto_parse_line(buf, &msg) == PROTO_MSG_ACK);
  assert(msg.ack.period_ms == 500);
  assert(msg.ack.adv_ms == 800);
  assert(msg.ack.filt == 2);
  assert(msg.ack.s2_mode == 2);

  /* 6. Kiem tra khung rac / loi dinh dang */
  assert(proto_parse_line("INVALID_GARBAGE", &msg) == PROTO_ERR_FORMAT);

  printf("ALL PROTOCOL UNIT TESTS PASSED!\n");
  return 0;
}
