// SPDX-License-Identifier: Apache-2.0
// Pico 安装模式与刷机前检查。/ Pico install modes and checks before flashing.

const partitionTableAddress = 0x8000;
const slots = [0x10000, 0x910000];
const appProjectOffset = 80;
const appHeaderSize = 112;
const appMagic = 0xabcd5432;
const efuseCryptCountAddress = 0x60007034;
const efuseSecureBootAddress = 0x60007038;

const errors = {
  failed_initialize: "未能初始化 Pico 的刷机连接。设备尚未擦除或写入。",
  wrong_target: "设备芯片或内部闪存容量与小纸 Pico 不符，已停止安装。",
  protected_target: "设备启用了安全启动或闪存加密，网页安装已停止。",
  failed_preflight: "无法核对设备的闪存或安全状态，设备尚未擦除或写入。",
  failed_firmware_download: "已校验的固件读取失败，设备尚未擦除或写入。请刷新页面后重试。",
  incompatible_layout: "设备上的分区表与本版不一致，无法保留数据重装。本次未写入。",
  foreign_firmware: "未在设备上识别到 if-ink OS，无法保留数据重装。本次未写入。",
  erase_failed: "擦除过程中连接失败，设备数据可能已部分清除。请重新进入 BOOT 模式并执行完整安装。",
  write_failed: "固件写入未完成。请重新进入 BOOT 模式，再选择适合的安装方式重试。",
};

export function resetPicoInstall(dialog) {
  dialog.picoMode = "";
  dialog.picoEraseApproved = false;
  dialog.picoBootReady = false;
  dialog._state = "INSTALL";
  dialog._installConfirmed = false;
  dialog._installState = undefined;
}

function updatePicoInstall(dialog, field, value) {
  dialog[field] = value;
  if (field === "picoMode") dialog.picoEraseApproved = false;
  dialog.requestUpdate();
}

function isConfirmed(dialog) {
  return dialog.picoMode === "preserve" ||
    (dialog.picoMode === "clean" && dialog.picoEraseApproved === true);
}

export function renderPicoInstall(dialog, html) {
  const state = dialog._installState;
  const close = () => dialog._closeDialog();

  if (!dialog._installConfirmed) {
    const clean = dialog.picoMode === "clean";
    const preserve = dialog.picoMode === "preserve";
    return ["选择安装方式", html`
      <div slot="content">
        <p>目标固件 <strong>${dialog._manifest.name} ${dialog._manifest.version}</strong></p>
        <fieldset aria-label="安装方式">
          <legend>这台 Pico 目前的情况</legend>
          <p><label><input type="radio" name="pico-install-mode" .checked=${clean}
            @change=${() => updatePicoInstall(dialog, "picoMode", "clean")}>
            <strong>首次安装、从其他固件换装或清空恢复</strong>
          </label></p>
          <p><label><input type="radio" name="pico-install-mode" .checked=${preserve}
            @change=${() => updatePicoInstall(dialog, "picoMode", "preserve")}>
            <strong>已安装 if-ink OS，保留数据重装</strong>
          </label></p>
        </fieldset>
        ${clean ? html`
          <p><strong>设备内部的数据会被清除。</strong>包括旧固件、系统设置、WiFi、阅读进度和书签。请先使用原系统提供的方式导出需要的资料，并把旧 TF 卡内容复制到电脑。来自其他固件的配置和阅读记录无法直接恢复到 if-ink OS。</p>
          <p>刷机只写设备内部闪存。TF 卡可以关机后取出，待设备成功启动并能保存设置、扫描 WiFi 后，再关机装回。旧卡无需先格式化。</p>
          <label><input type="checkbox" .checked=${dialog.picoEraseApproved}
            @change=${event => updatePicoInstall(dialog, "picoEraseApproved", event.currentTarget.checked)}>
            我已备份需要的资料，或确认不需要备份
          </label>
        ` : preserve ? html`
          <p>安装前会核对设备上的分区和固件。建议先在 if-ink OS 的「设置 → 保存与恢复」选择「保存当前配置到 TF 卡」。日常更新可使用设备内的在线升级。</p>
        ` : ""}
        <p><label><input type="checkbox" .checked=${dialog.picoBootReady}
          @change=${event => updatePicoInstall(dialog, "picoBootReady", event.currentTarget.checked)}>
          我已手动让 Pico 进入 BOOT 模式
        </label></p>
      </div>
      <div slot="actions">
        <ew-text-button @click=${close}>取消</ew-text-button>
        <ew-text-button ?disabled=${!isConfirmed(dialog)} @click=${dialog._confirmInstall}>
          ${clean ? "擦除并安装" : preserve ? "保留数据并重装" : "开始安装"}
        </ew-text-button>
      </div>
    `, false];
  }

  if (state?.state === "error") {
    const code = state.code;
    const bootHelp = code === "failed_initialize" || code === "write_failed" || code === "erase_failed";
    const useClean = code === "incompatible_layout" || code === "foreign_firmware";
    return ["安装失败", html`
      <div slot="content">
        <p><strong>${errors[code]}</strong></p>
        ${bootHelp ? html`
          <ol>
            <li>保持 Pico 开机，拔掉 USB 数据线。</li>
            <li>快速按两次电源键，第三次按住，等背灯红白交替闪烁并熄灭后松手。</li>
            <li>插回 USB，关闭此窗口，重新选择 Pico 对应的串口，并勾选「我已手动让 Pico 进入 BOOT 模式」。</li>
          </ol>
          <p>如果找不到串口，关闭占用串口的软件或其他刷机网页，使用数据线直连电脑。</p>
          <p><a href="https://dot.mindreset.tech/docs/read_0/start" target="_blank" rel="noopener noreferrer">小纸官方刷机模式说明</a></p>
        ` : useClean ? html`<p>如果要换装或清空恢复，请先备份资料，关闭此窗口后重新选择对应的安装方式。</p>` : ""}
      </div>
      <div slot="actions"><ew-text-button @click=${close}>关闭</ew-text-button></div>
    `, false];
  }

  if (state?.state === "finished") {
    return ["安装完成", html`
      <div slot="content">
        <p>固件已写入。等待 Pico 启动；如果设备仍停在 BOOT，拔掉 USB，按住电源键约 10 秒关机，再按住约 1 秒开机。</p>
        <p>如果刷机时取出了旧 TF 卡，先确认设备能保存设置并扫描 WiFi，再关机装回旧卡。书籍和文档分别放入 <code>books</code> 和 <code>markdown</code>。</p>
      </div>
      <div slot="actions"><ew-text-button @click=${close}>完成</ew-text-button></div>
    `, false];
  }

  const progress = state?.percent;
  return ["正在安装", dialog._renderProgress(html`
    ${state?.message ?? "正在连接 Pico…"}<br>
    安装期间请保持 USB 连接。
  `, progress), false];
}

function requireInstall(condition, code) {
  if (!condition) throw new Error(code);
}

function isIfInkHeader(bytes) {
  if (bytes.length !== appHeaderSize || bytes[0] !== 0xe9) return false;
  const header = new DataView(bytes.buffer, bytes.byteOffset, bytes.byteLength);
  const project = new TextDecoder().decode(bytes.subarray(appProjectOffset)).split("\0")[0];
  return header.getUint32(32, true) === appMagic && project === "Read_Pico_IF";
}

async function verifyPreserveTarget(loader, parts) {
  const table = parts.find(part => part.address === partitionTableAddress);
  requireInstall(table, "failed_firmware_download");
  const current = await loader.readFlash(table.address, table.data.length);
  requireInstall(current.length === table.data.length &&
    table.data.every((byte, index) => byte === current[index]), "incompatible_layout");
  for (const address of slots) {
    if (isIfInkHeader(await loader.readFlash(address, appHeaderSize))) return;
  }
  throw new Error("foreign_firmware");
}

export async function runPicoInstall(dialog, {createTransport, createLoader, restart}) {
  if (dialog._installConfirmed || !isConfirmed(dialog)) return;
  const erase = dialog.picoMode === "clean";
  const bootReady = dialog.picoBootReady;
  const report = (state, details = {}) => { dialog._installState = {state, ...details}; };
  dialog._installConfirmed = true;
  let transport;
  let failure = "failed_firmware_download";
  let finished = false;
  try {
    report("preparing", {message: "正在检查安装文件…"});
    const [build] = dialog._manifest.builds;
    requireInstall(build.chipFamily === "ESP32-S3" && build.parts.length === 4, failure);
    const parts = await Promise.all(build.parts.map(async part => {
      const response = await fetch(new URL(part.path, location.href));
      requireInstall(response.ok, failure);
      const data = new Uint8Array(await response.arrayBuffer());
      requireInstall(data.length === part.size, failure);
      return {data, address: part.offset};
    }));

    failure = "failed_initialize";
    report("initializing", {message: "正在连接 Pico…"});
    if (dialog.port.readable || dialog.port.writable) await dialog.port.close();
    transport = createTransport(dialog.port);
    const loader = createLoader(transport);
    await loader.main(bootReady ? "no_reset" : "default_reset");
    requireInstall(loader.chip?.CHIP_NAME === "ESP32-S3", "wrong_target");

    failure = "failed_preflight";
    report("preparing", {message: "正在核对设备的闪存和分区…"});
    requireInstall(await loader.detectFlashSize() === "16MB", "wrong_target");
    // 与 Espressif ESP32-S3 Flash 加密、Secure Boot 位定义一致。/ ESP32-S3 eFuse flags.
    const cryptCount = (await loader.readReg(efuseCryptCountAddress) >>> 18) & 7;
    const encryption = ((cryptCount ^ (cryptCount >>> 1) ^ (cryptCount >>> 2)) & 1) !== 0;
    const secureBoot = ((await loader.readReg(efuseSecureBootAddress) >>> 20) & 1) !== 0;
    requireInstall(!encryption && !secureBoot, "protected_target");
    if (!erase) await verifyPreserveTarget(loader, parts);

    if (erase) {
      failure = "erase_failed";
      report("erasing", {message: "正在擦除设备内部闪存…"});
      await loader.eraseFlash();
    }

    failure = "write_failed";
    const total = parts.reduce((sum, part) => sum + part.data.length, 0);
    const prefixes = parts.map((_, index) =>
      parts.slice(0, index).reduce((sum, part) => sum + part.data.length, 0));
    report("writing", {message: "正在写入固件…", percent: 0});
    await loader.writeFlash({
      fileArray: parts, flashSize: "keep", flashMode: "keep", flashFreq: "keep",
      eraseAll: false, compress: true,
      reportProgress(index, written, length) {
        if (!length || !parts[index]) return;
        const percent = Math.floor(100 *
          (prefixes[index] + parts[index].data.length * written / length) / total);
        report("writing", {message: "正在写入固件…", percent: Math.min(100, percent)});
      },
    });
    // 写入成功后尝试复位。/ A failed reset does not undo a completed write.
    try { await restart(transport, loader); } catch (error) { console.warn(error); }
    finished = true;
  } catch (error) {
    console.error(error);
    if (Object.hasOwn(errors, error?.message)) failure = error.message;
  } finally {
    // 完成清理后才允许关闭并重连。/ Finish cleanup before offering a new connection.
    if (transport) {
      try { await transport.disconnect(); } catch (error) { console.warn(error); }
    }
    report(finished ? "finished" : "error", finished ? {} : {code: failure});
  }
}
