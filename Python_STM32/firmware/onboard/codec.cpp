// codec.cpp — TLV320ADC5140 configuration; see codec.h

#include "codec.h"

#include "i2c1.h"

namespace {

// Page 0 registers (SBAS892A §8.6.1.1).
constexpr uint8_t reg_asi_cfg0      = 0x07;
constexpr uint8_t reg_asi_cfg1      = 0x08;
constexpr uint8_t reg_asi_ch1       = 0x0B;  // ASI_CH1..4 = 0x0B..0x0E
constexpr uint8_t reg_ch1_cfg0      = 0x3C;  // CHx_CFG0 every 5 registers
constexpr uint8_t reg_ch1_cfg1      = 0x3D;  // CHx_CFG1 every 5 registers
constexpr uint8_t ch_stride         = 5;
constexpr uint8_t reg_dsp_cfg0      = 0x6B;
constexpr uint8_t reg_in_ch_en      = 0x73;
constexpr uint8_t reg_asi_out_ch_en = 0x74;
constexpr uint8_t reg_pwr_cfg       = 0x75;

// ASI_CFG0: TDM (D7–6 = 0), 32-bit words (D5–4 = 3), default clock and FSYNC
// polarity, TX_FILL = 1: unused cycles Hi-Z on the shared data line.
constexpr uint8_t asi_cfg0 = 0x31;

// ASI_CFG1: LSB driven for a full cycle, bus keeper only during the LSB (2),
// no slot offset. Kept with both codecs on the line: at a slot boundary one
// codec's LSB hands over to the other's MSB on the same clock edge, and the
// LSB of a 32-bit word is far below the converter's ~108 dB noise floor, so
// a half-cycle LSB (TX_LSB = 1) would buy nothing measurable.
constexpr uint8_t asi_cfg1 = 0x40;

// CHx_CFG0: INTYP 0 (default), INSRC 0 (differential), DC 1 (DC-coupled),
// IMP 1 (10 kΩ), DREEN 0 (DRE and AGC off).
constexpr uint8_t ch_cfg0 = 0x14;

// CHx_CFG1: gain in D7–2, 1 dB steps.
constexpr uint8_t ch_cfg1 = codec_gain_db << 2;

// DSP_CFG0: decimation filter linear phase (0), no channel summing (0),
// HPF_SEL 1: the built-in high-pass, 0.00025 × fS = 8 Hz at 32 kHz. It removes the
// channels' offsets, which would otherwise add up in the sum and click when
// gains change. The instrument itself will use a 0.5 Hz corner.
constexpr uint8_t dsp_cfg0 = 0x01;

constexpr uint8_t in_ch_en_1_4  = 0xF0;
constexpr uint8_t out_ch_en_1_4 = 0xF0;
constexpr uint8_t pwr_cfg_on    = 0x60;  // ADC_PDZ | PLL_PDZ; MICBIAS stays off

void write_checked(uint8_t addr, uint8_t reg, uint8_t value, codec_config_result &r) {
  r.writes++;
  if (i2c1_write_reg(addr, reg, value) != i2c_result::ok) {
    r.errors++;
    return;
  }
  uint8_t back = 0;
  if (i2c1_read_reg(addr, reg, back) != i2c_result::ok) {
    r.errors++;
    return;
  }
  if (back != value) {
    if (r.mismatches == 0) {
      r.bad_reg  = reg;
      r.bad_read = back;
    }
    r.mismatches++;
  }
}

}  // namespace

codec_config_result codec_configure(uint8_t addr7, uint8_t first_slot, bool outputs_on) {
  codec_config_result r = {};

  write_checked(addr7, reg_asi_cfg0, asi_cfg0, r);
  write_checked(addr7, reg_asi_cfg1, asi_cfg1, r);
  for (uint8_t ch = 0; ch < 4; ch++) {
    write_checked(addr7, reg_asi_ch1 + ch, first_slot + ch, r);  // primary SDOUT
    write_checked(addr7, reg_ch1_cfg0 + ch * ch_stride, ch_cfg0, r);
    write_checked(addr7, reg_ch1_cfg1 + ch * ch_stride, ch_cfg1, r);
  }
  write_checked(addr7, reg_dsp_cfg0, dsp_cfg0, r);

  // SBAS892A §8.4.3: channel enables, then output enables, then power last.
  write_checked(addr7, reg_in_ch_en, in_ch_en_1_4, r);
  write_checked(addr7, reg_asi_out_ch_en, outputs_on ? out_ch_en_1_4 : 0x00, r);
  write_checked(addr7, reg_pwr_cfg, pwr_cfg_on, r);
  return r;
}
