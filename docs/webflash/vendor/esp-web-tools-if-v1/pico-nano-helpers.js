// SPDX-License-Identifier: Apache-2.0
// Adapted from PicoNano installer/reset.js and the MD5 helper in installer/plan.js.
// https://github.com/windssea/pico_nano/tree/main/installer
// Modification for if-ink OS: separated the two helpers from the installer UI.

/// ESP32-S3 原生USB会话维护与复位：禁用下载期间RTC看门狗/自动喂SWD，刷写后清下载标志并触发RTC watchdog，不修改Flash/eFuse。
/// ESP32-S3 native USB session guard and reset: disable RTC WDT / auto-feed SWD during flashing, and clear download latch then trigger RTC watchdog after flash without Flash/eFuse changes.

const RTC_CNTL_WDTCONFIG0_REG = 0x60008098;
const RTC_CNTL_WDTCONFIG1_REG = 0x6000809c;
const RTC_CNTL_WDTWPROTECT_REG = 0x600080b0;
const RTC_CNTL_WDT_WKEY = 0x50d83aa1;
const RTC_CNTL_SWD_CONF_REG = 0x600080b4;
const RTC_CNTL_SWD_WPROTECT_REG = 0x600080b8;
const RTC_CNTL_SWD_WKEY = 0x8f1d312a;
const RTC_CNTL_SWD_AUTO_FEED_EN = 0x80000000;
const RTC_CNTL_OPTION1_REG = 0x6000812c;

function isNativeUsb(portInfo) {
  return portInfo?.usbVendorId === 0x303a && portInfo?.usbProductId === 0x1001;
}

/// 与 esptool 5.3.1 ESP32S3ROM.disable_watchdogs 对齐：原生 USB-Serial/JTAG 下关闭 RTC WDT 并开启 SWD 自动喂狗，避免读取或写入期间复位。
/// Match esptool 5.3.1 ESP32S3ROM.disable_watchdogs: disable RTC WDT and enable SWD auto-feed on native USB-Serial/JTAG to prevent mid-session resets.
export async function disableNativeWatchdogs(loader, portInfo) {
  if (loader.chip.CHIP_NAME !== "ESP32-S3") throw new Error("看门狗目标不是 ESP32-S3");
  if (!isNativeUsb(portInfo)) return false;
  await loader.writeReg(RTC_CNTL_WDTWPROTECT_REG, RTC_CNTL_WDT_WKEY);
  await loader.writeReg(RTC_CNTL_WDTCONFIG0_REG, 0);
  await loader.writeReg(RTC_CNTL_WDTWPROTECT_REG, 0);
  await loader.writeReg(RTC_CNTL_SWD_WPROTECT_REG, RTC_CNTL_SWD_WKEY);
  const swd = await loader.readReg(RTC_CNTL_SWD_CONF_REG);
  await loader.writeReg(RTC_CNTL_SWD_CONF_REG, ((swd | RTC_CNTL_SWD_AUTO_FEED_EN) >>> 0));
  await loader.writeReg(RTC_CNTL_SWD_WPROTECT_REG, 0);
  return true;
}

export async function resetAfterFlash(loader, portInfo, sleep = (ms) => new Promise((resolve) => setTimeout(resolve, ms))) {
  if (loader.chip.CHIP_NAME !== "ESP32-S3") throw new Error("复位目标不是 ESP32-S3");
  const nativeUsb = isNativeUsb(portInfo);
  // 与esptool 5.3.1相同，仅清FORCE_DOWNLOAD_BOOT位。 / Match esptool 5.3.1, clearing only FORCE_DOWNLOAD_BOOT.
  await loader.writeReg(RTC_CNTL_OPTION1_REG, 0, 1);
  if (!nativeUsb) { await loader.after("hard_reset"); return; }
  await loader.writeReg(RTC_CNTL_WDTWPROTECT_REG, RTC_CNTL_WDT_WKEY);
  await loader.writeReg(RTC_CNTL_WDTCONFIG1_REG, 2000);
  // 系统复位可能先于响应，连接丢失不等同写入失败。 / Reset may precede the response; disconnect is not a flash failure.
  let responseLost = false;
  try { await loader.writeReg(RTC_CNTL_WDTCONFIG0_REG, ((1 << 31) | (5 << 28) | (1 << 8) | 2) >>> 0); }
  catch { responseLost = true; }
  if (!responseLost) {
    try { await loader.writeReg(RTC_CNTL_WDTWPROTECT_REG, 0); } catch { responseLost = true; }
  }
  await sleep(500);
  return { nativeUsb: true, responseLost };
}

/// 计算 MD5 十六进制摘要（esptool 校验写入用）。/ MD5 hex digest used to verify esptool writes.
export function md5(bytes) {
  const s = [7, 12, 17, 22, 5, 9, 14, 20, 4, 11, 16, 23, 6, 10, 15, 21];
  const k = new Uint32Array(64);
  for (let i = 0; i < 64; i++) k[i] = Math.floor(Math.abs(Math.sin(i + 1)) * 2 ** 32) >>> 0;
  const length = bytes.length;
  const padded = new Uint8Array(((length + 72) >>> 6) << 6);
  padded.set(bytes);
  padded[length] = 0x80;
  const view = new DataView(padded.buffer);
  view.setUint32(padded.length - 8, (length * 8) >>> 0, true);
  view.setUint32(padded.length - 4, Math.floor(length / 0x20000000), true);
  let a0 = 0x67452301, b0 = 0xefcdab89, c0 = 0x98badcfe, d0 = 0x10325476;
  const m = new Uint32Array(16);
  for (let block = 0; block < padded.length; block += 64) {
    for (let i = 0; i < 16; i++) m[i] = view.getUint32(block + i * 4, true);
    let a = a0, b = b0, c = c0, d = d0;
    for (let i = 0; i < 64; i++) {
      let f, g;
      if (i < 16) { f = (b & c) | (~b & d); g = i; }
      else if (i < 32) { f = (d & b) | (~d & c); g = (5 * i + 1) & 15; }
      else if (i < 48) { f = b ^ c ^ d; g = (3 * i + 5) & 15; }
      else { f = c ^ (b | ~d); g = (7 * i) & 15; }
      const shift = s[(i >> 4) * 4 + (i & 3)];
      const sum = (a + f + k[i] + m[g]) >>> 0;
      a = d; d = c; c = b;
      b = (b + ((sum << shift) | (sum >>> (32 - shift)))) >>> 0;
    }
    a0 = (a0 + a) >>> 0; b0 = (b0 + b) >>> 0; c0 = (c0 + c) >>> 0; d0 = (d0 + d) >>> 0;
  }
  let hex = "";
  for (const word of [a0, b0, c0, d0]) for (let i = 0; i < 4; i++) hex += ((word >>> (i * 8)) & 0xff).toString(16).padStart(2, "0");
  return hex;
}
