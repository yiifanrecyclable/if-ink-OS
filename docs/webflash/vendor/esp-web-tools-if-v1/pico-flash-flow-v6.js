// SPDX-License-Identifier: Apache-2.0
// Pico 安装模式与刷机前检查。/ Pico install modes and checks before flashing.

const partitionTableAddress = 0x8000;
const partitionTableBytes = 0xc00;
const nvsAddress = 0x9000;
const nvsBytes = 0x5000;
const firstSetupKey = new TextEncoder().encode("IFINK_SETUP_V1\0");
const firstSetupSHA256 = "1fc5170068f47fd310a8adb236701aba44847f0153765b8175619b2eb4c9ec68";
const slots = [0x10000, 0x910000];
const appProjectOffset = 80;
const appHeaderSize = 112;
const appMagic = 0xabcd5432;
const efuseCryptCountAddress = 0x60007034;
const efuseSecureBootAddress = 0x60007038;

const errors = {
  failed_port_open: "无法打开串口。请关闭其他刷机网页和串口工具，再重新选择 Pico 的串口。",
  failed_sync: "串口已打开，但未能识别 Pico。请先手动进入 BOOT 模式，再重新选择串口。",
  failed_stub: "已识别 ESP32-S3，但未能启动刷机程序。请用数据线直连电脑，重新进入 BOOT 模式后再试。",
  connection_lost: "Pico 的串口已断开。请重新连接设备，再选择新出现的串口。",
  wrong_target: "设备芯片或内部闪存容量与小纸 Pico 不符，已停止安装。",
  protected_target: "设备启用了安全启动或闪存加密，网页安装已停止。",
  failed_preflight: "无法核对设备的闪存或安全状态，设备尚未擦除或写入。",
  failed_partition_read: "已识别 Pico，但无法读回分区表。请重新连接后再检测。设备尚未擦除或写入。",
  failed_firmware_download: "已校验的固件读取失败，设备尚未擦除或写入。请刷新页面后重试。",
  unsupported_target_layout: "安装包使用了网页暂不支持的分区布局，设备尚未擦除或写入。",
  incompatible_layout: "设备上的分区表与本版不一致，无法保留数据重装。本次未写入。",
  foreign_firmware: "未在设备上识别到 if-ink OS，无法保留数据重装。本次未写入。",
  erase_failed: "擦除过程中连接失败，设备数据可能已部分清除。请重新进入 BOOT 模式并执行完整安装。",
  nvs_not_erased: "未能确认旧设置区已清空，已停止写入固件。请重新进入 BOOT 模式后重试完整安装。",
  write_failed: "固件写入未完成。请重新进入 BOOT 模式，再选择适合的安装方式重试。",
};

export function resetPicoInstall(dialog) {
  dialog.picoMode = "";
  dialog.picoEraseApproved = false;
  dialog.picoBootReady = false;
  dialog.picoConnection = undefined;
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

function supportsFirstSetup(parts) {
  const firmware = parts.find(part => part.address === slots[0])?.data;
  if (!firmware) return false;
  let offset = firmware.indexOf(firstSetupKey[0]);
  while (offset >= 0) {
    if (firstSetupKey.every((byte, index) => firmware[offset + index] === byte)) return true;
    offset = firmware.indexOf(firstSetupKey[0], offset + 1);
  }
  return false;
}

async function firstSetupImage() {
  const response = await fetch(new URL("./first-setup-nvs-v1.bin", import.meta.url));
  requireInstall(response.ok, "failed_firmware_download");
  const data = new Uint8Array(await response.arrayBuffer());
  requireInstall(data.length === nvsBytes, "failed_firmware_download");
  const digest = new Uint8Array(await crypto.subtle.digest("SHA-256", data));
  const sha = Array.from(digest, value => value.toString(16).padStart(2,"0")).join("");
  requireInstall(sha === firstSetupSHA256, "failed_firmware_download");
  return {address: nvsAddress, data};
}

function renderBootHelp(html) {
  return html`
    <ol>
      <li>保持 Pico 开机，拔掉 USB 数据线。</li>
      <li>快速按两次电源键，第三次按住，等背灯红白交替闪烁并熄灭后松手。</li>
      <li>插回数据线，重新选择新出现的串口，再勾选「我已手动让 Pico 进入 BOOT 模式」。</li>
    </ol>
    <p><a href="https://dot.mindreset.tech/docs/read_0/start#enter-flashing-mode-boot-mode" target="_blank" rel="noopener noreferrer">小纸官方刷机模式说明</a></p>
  `;
}

export function renderPicoInstall(dialog, html) {
  const state = dialog._installState;
  const close = () => dialog._closeDialog();

  if (!state || state.state === "checking" || state.state === "check-error") {
    const checking = state?.state === "checking";
    const error = state?.state === "check-error" ? state.code : undefined;
    const needsBoot = error === "failed_sync" || error === "failed_stub";
    return [error ? "连接检测失败" : "检测 Pico 连接", html`
      <div slot="content" aria-live="polite">
        <p>目标固件 <strong>${dialog._manifest.name} ${dialog._manifest.version}</strong></p>
        <p>此步骤只检测连接，可能让设备重启进入 BOOT 模式。设备闪存和 TF 卡均不会被擦除或写入。</p>
        ${checking ? html`<p role="status">${state.message}</p>` : html`
          ${error ? html`<p><strong>${errors[error]}</strong></p>` : ""}
          ${needsBoot ? renderBootHelp(html) : ""}
          <p><label><input type="checkbox" .checked=${dialog.picoBootReady}
            @change=${event => updatePicoInstall(dialog, "picoBootReady", event.currentTarget.checked)}>
            我已手动让 Pico 进入 BOOT 模式
          </label></p>
        `}
      </div>
      <div slot="actions">
        <ew-text-button ?disabled=${checking} @click=${close}>关闭</ew-text-button>
        <ew-text-button ?disabled=${checking || error === "wrong_target" || error === "protected_target" || error === "connection_lost"}
          @click=${dialog._checkPicoConnection}>${error ? "重试检测" : "检测连接"}</ew-text-button>
      </div>
    `, false];
  }

  if (state.state === "choosing") {
    const clean = dialog.picoMode === "clean";
    const preserve = dialog.picoMode === "preserve";
    return ["选择安装方式", html`
      <div slot="content">
        <p>目标固件 <strong>${dialog._manifest.name} ${dialog._manifest.version}</strong></p>
        <p>已识别 Pico（ESP32-S3，16 MB）。请保持 USB 连接，再选择安装方式。</p>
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
    const bootHelp = code === "write_failed" || code === "erase_failed" || code === "nvs_not_erased";
    const useClean = code === "incompatible_layout" || code === "foreign_firmware";
    return ["安装失败", html`
      <div slot="content">
        <p><strong>${errors[code]}</strong></p>
        ${bootHelp ? renderBootHelp(html) : useClean ? html`<p>如果要换装或清空恢复，请先备份资料，关闭此窗口后重新选择对应的安装方式。</p>` : ""}
      </div>
      <div slot="actions"><ew-text-button @click=${close}>关闭</ew-text-button></div>
    `, false];
  }

  if (state?.state === "finished") {
    return ["安装完成", html`
      <div slot="content">
        <p>固件已写入，四段均通过设备端校验。${state.restartUncertain ? "自动重启结果未确认。" : "已发送重启指令。"}
          如果设备仍停在 BOOT，拔掉 USB，按住电源键约 10 秒关机，再按住约 1 秒开机。</p>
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

function verifyCleanTargetLayout(parts) {
  const table = parts.find(part => part.address === partitionTableAddress)?.data;
  requireInstall(table?.length === partitionTableBytes, "unsupported_target_layout");
  const entries = new DataView(table.buffer, table.byteOffset, table.length);
  for (let offset = 0; offset + 32 <= table.length; offset += 32) {
    if (entries.getUint16(offset, true) !== 0x50aa) break;
    if (table[offset + 2] === 1 && table[offset + 3] === 2 &&
        entries.getUint32(offset + 4, true) === nvsAddress &&
        entries.getUint32(offset + 8, true) === nvsBytes) return;
  }
  throw new Error("unsupported_target_layout");
}

export async function releasePicoConnection(dialog) {
  const connection = dialog.picoConnection;
  if (!connection) return;
  dialog.picoConnection = undefined;
  const {port, transport, onDisconnect} = connection;
  port.removeEventListener("disconnect", onDisconnect);
  if (port.readable || port.writable) {
    try { await transport.disconnect(); } catch (error) { console.warn(error); }
  }
}

function requireConnected(connection) {
  requireInstall(connection && !connection.lost && connection.port.readable &&
    connection.port.writable, "connection_lost");
}

export async function checkPicoConnection(dialog, {createTransport, createLoader}) {
  const state = dialog._installState?.state;
  if (state && state !== "check-error") return;
  let failure;
  const stage = (code, message) => {
    failure = code;
    dialog._installState = {state: "checking", message};
  };
  stage("failed_port_open", "正在打开串口…");
  try {
    const port = dialog.port;
    const transport = createTransport(port);
    const connection = {port, transport, lost: false, onDisconnect};
    function onDisconnect() {
      connection.lost = true;
      if (dialog._installState?.state === "choosing") {
        dialog._installState = {state: "check-error", code: "connection_lost"};
        void releasePicoConnection(dialog);
      }
    }
    port.addEventListener("disconnect", onDisconnect);
    dialog.picoConnection = connection;
    const open = transport.connect.bind(transport);
    transport.connect = async (...args) => {
      await open(...args);
      stage("failed_sync", "串口已打开，正在识别 Pico…");
    };
    const loader = connection.loader = createLoader(transport);
    await loader.detectChip(dialog.picoBootReady ? "no_reset" : "default_reset");
    requireInstall(loader.chip?.CHIP_NAME === "ESP32-S3", "wrong_target");

    stage("failed_preflight", "正在核对设备的安全状态…");
    // 与 Espressif ESP32-S3 Flash 加密、Secure Boot 位定义一致。/ ESP32-S3 eFuse flags.
    const cryptCount = (await loader.readReg(efuseCryptCountAddress) >>> 18) & 7;
    const encryption = ((cryptCount ^ (cryptCount >>> 1) ^ (cryptCount >>> 2)) & 1) !== 0;
    const secureBoot = ((await loader.readReg(efuseSecureBootAddress) >>> 20) & 1) !== 0;
    requireInstall(!encryption && !secureBoot, "protected_target");

    stage("failed_stub", "已识别 Pico，正在启动刷机程序…");
    await loader.startStub(port);

    stage("failed_preflight", "正在检查设备的闪存容量…");
    requireInstall(await loader.detectFlashSize() === 16 * 1024 * 1024, "wrong_target");
    stage("failed_partition_read", "正在读取设备分区表…");
    requireInstall((await loader.readFlash(partitionTableAddress, partitionTableBytes)).length === partitionTableBytes,
      "failed_partition_read");
    requireConnected(connection);
    dialog._installState = {state: "choosing"};
  } catch (error) {
    console.error(error);
    const code = dialog.picoConnection?.lost ? "connection_lost" :
      Object.hasOwn(errors, error?.message) ? error.message : failure;
    await releasePicoConnection(dialog);
    dialog._installState = {state: "check-error", code};
  }
}

export async function runPicoInstall(dialog, restart) {
  if (dialog._installState?.state !== "choosing" || !isConfirmed(dialog)) return;
  const erase = dialog.picoMode === "clean";
  const connection = dialog.picoConnection;
  const report = (state, details = {}) => { dialog._installState = {state, ...details}; };
  let failure = "failed_firmware_download";
  let finished = false;
  let restartUncertain = false;
  try {
    report("preparing", {message: "正在检查安装文件…"});
    requireConnected(connection);
    const {port, loader} = connection;
    const [build] = dialog._manifest.builds;
    requireInstall(build.chipFamily === "ESP32-S3" && build.parts.length === 4, failure);
    const parts = await Promise.all(build.parts.map(async part => {
      const response = await fetch(new URL(part.path, location.href));
      requireInstall(response.ok, failure);
      const data = new Uint8Array(await response.arrayBuffer());
      requireInstall(data.length === part.size, failure);
      return {data, address: part.offset};
    }));

    failure = "failed_preflight";
    report("preparing", {message: "正在核对设备和分区…"});
    requireConnected(connection);
    if (erase) verifyCleanTargetLayout(parts);
    else await verifyPreserveTarget(loader, parts);
    requireConnected(connection);
    const setup = erase && supportsFirstSetup(parts) ? await firstSetupImage() : null;
    requireConnected(connection);

    if (erase) {
      failure = "erase_failed";
      report("erasing", {message: "正在擦除设备内部闪存…"});
      await loader.eraseFlash();
      failure = "nvs_not_erased";
      const erased = await loader.readFlash(nvsAddress, nvsBytes);
      requireInstall(erased.length === nvsBytes && erased.every(byte => byte === 0xff), failure);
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
    if (setup) {
      await loader.writeFlash({
        fileArray: [setup], flashSize: "keep", flashMode: "keep", flashFreq: "keep",
        eraseAll: false, compress: true,
      });
      const written = await loader.readFlash(setup.address, setup.data.length);
      requireInstall(written.length === setup.data.length &&
        setup.data.every((byte, index) => byte === written[index]), failure);
    }
    // 写入成功后尝试复位。/ A failed reset does not undo a completed write.
    try { restartUncertain = Boolean((await restart(port, loader))?.responseLost); }
    catch (error) { console.warn(error); restartUncertain = true; }
    finished = true;
  } catch (error) {
    console.error(error);
    if (Object.hasOwn(errors, error?.message)) failure = error.message;
  } finally {
    await releasePicoConnection(dialog);
    report(finished ? "finished" : "error", finished ? {restartUncertain} : {code: failure});
  }
}
