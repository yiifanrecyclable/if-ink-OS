// SPDX-License-Identifier: Apache-2.0
import {ESPLoader, Transport} from "./esptool-js-0.5.7/bundle.js";
import {disableNativeWatchdogs, md5, resetAfterFlash} from "./pico-nano-helpers.js";

export function createPicoTransport(port) {
  const transport = new Transport(port, false);
  // esptool-js 0.5.7 formats some packet traces even with tracing disabled.
  transport.trace = () => {};
  transport.hexConvert = () => "";
  return transport;
}

export function createPicoLoader(transport) {
  const loader = new ESPLoader({transport, baudrate: 115200, romBaudrate: 115200});
  return {
    get chip() { return loader.chip; },
    async detectChip(reset) { await loader.detectChip(reset); },
    readReg: address => loader.readReg(address),
    async startStub(port) {
      await loader.chip.postConnect?.(loader);
      await loader.runStub();
      if (loader.syncStubDetected) loader.IS_STUB = true;
      await disableNativeWatchdogs(loader, port.getInfo());
    },
    async detectFlashSize() { return await loader.getFlashSize() * 1024; },
    readFlash: (address, size) => loader.readFlash(address, size),
    eraseFlash: () => loader.eraseFlash(),
    writeFlash(options) {
      return loader.writeFlash({
        ...options,
        fileArray: options.fileArray.map(({address, data}) => ({
          address, data: loader.ui8ToBstr(data),
        })),
        calculateMD5Hash: bytes => md5(loader.bstrToUi8(bytes)),
      });
    },
    restart: port => resetAfterFlash(loader, port.getInfo()),
  };
}

export function restartPico(port, loader) {
  return loader.restart(port);
}
