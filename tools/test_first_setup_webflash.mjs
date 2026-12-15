// SPDX-License-Identifier: Apache-2.0
// Exercise the actual browser flow with an in-memory Pico and real release layout files.
import assert from "node:assert/strict";
import fs from "node:fs/promises";
import path from "node:path";
import {fileURLToPath, pathToFileURL} from "node:url";

const root = fileURLToPath(new URL("../",import.meta.url));
const vendor = path.join(root,"../ifink-site/install/webflash/vendor/esp-web-tools-if-v1/");
const build = path.resolve(process.argv[2] ?? path.join(root,"build/first-setup-idf"));
const at = new Map([
  [0, "bootloader/bootloader.bin"],
  [0x8000, "partition_table/partition-table.bin"],
  [0x10000, "Read_Pico_IF.bin"],
  [0xd10000, "ota_data_initial.bin"],
]);
const parts = await Promise.all([...at].map(async ([offset, name]) => {
  let bytes = new Uint8Array(await fs.readFile(path.join(build,name)));
  return {offset, bytes, size: bytes.length, path: "./part-"+offset};
}));
const fileByOffset = new Map(parts.map(part => [part.offset,part.bytes]));
const firmware = fileByOffset.get(0x10000);
assert.ok(Buffer.from(firmware).includes(Buffer.from("IFINK_SETUP_V1\0")));
const seed = new Uint8Array(await fs.readFile(path.join(vendor,"first-setup-nvs-v1.bin")));
const {runPicoInstall} = await import(pathToFileURL(path.join(vendor,"pico-flash-flow-v6.js")));
globalThis.location = {href:"https://ifink.invalid/install/"};

async function install(mode, options={}) {
  let nvs = Uint8Array.from({length: 0x5000}, () => 0x7b);
  const calls = [];
  globalThis.fetch = async url => {
    let data;
    if (url.pathname.endsWith("/first-setup-nvs-v1.bin")) {
      calls.push("fetch seed");
      data = seed.slice();
      if (options.invalidSeed) data[10] ^= 1;
    } else {
      const offset = Number(url.pathname.split("-").at(-1));
      data = fileByOffset.get(offset).slice();
      if (offset === 0x10000 && options.older) {
        const marker = Buffer.from(data.buffer).indexOf("IFINK_SETUP_V1\0");
        assert.ok(marker >= 0);
        data[marker] = 0;
      }
    }
    return {ok:true,arrayBuffer:async () => data.buffer};
  };
  const loader = {
    async eraseFlash() { calls.push("erase"); nvs.fill(255); },
    async readFlash(address,count) {
      if (address === 0x9000) return nvs.slice(0,count);
      return fileByOffset.get(address).slice(0,count);
    },
    async writeFlash({fileArray}) {
      calls.push(fileArray.map(item => item.address));
      for (const item of fileArray)
        if (item.address === 0x9000 && !options.failSeedWrite) nvs = item.data.slice();
    },
  };
  const dialog = {
    _installState:{state:"choosing"}, picoMode:mode, picoEraseApproved:!options.unapproved,
    _manifest:{builds:[{chipFamily:"ESP32-S3",parts}]},
    picoConnection:{
      port:{readable:true,writable:true,removeEventListener(){}},
      transport:{async disconnect(){}}, loader,
    },
  };
  const savedError = console.error;
  console.error = () => {};
  try {
    await runPicoInstall(dialog, async () => { calls.push("restart"); });
  } finally {
    console.error = savedError;
  }
  return {calls,nvs,status:dialog._installState};
}

const normal = [...at.keys()];
let result = await install("clean");
assert.deepEqual(result.calls,["fetch seed","erase",normal,[0x9000],"restart"]);
assert.deepEqual(result.nvs,seed);
assert.equal(result.status.state,"finished");
result = await install("preserve");
assert.deepEqual(result.calls,[normal,"restart"]);
assert.ok(result.nvs.every(byte => byte === 0x7b));
result = await install("clean",{older:true});
assert.deepEqual(result.calls,["erase",normal,"restart"]);
assert.ok(result.nvs.every(byte => byte === 255));
result = await install("clean",{invalidSeed:true});
assert.deepEqual(result.calls,["fetch seed"]);
assert.equal(result.status.state,"error");
result = await install("clean",{unapproved:true});
assert.deepEqual(result.calls,[]);
result = await install("clean",{failSeedWrite:true});
assert.deepEqual(result.calls,["fetch seed","erase",normal,[0x9000]]);
assert.equal(result.status.state,"error");
console.log("PASS: explicit clean install seed and readback, preservation/older firmware bypass, unapproved or invalid inputs, failed seed write stops restart.");
