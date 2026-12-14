'use strict';

const fs = require('fs');
const path = require('path');
const { pathToFileURL } = require('url');

async function main() {
  const target = process.argv[2];
  if (!target) {
    console.error('Usage: node web_runner.cjs <path-to-emscripten-es6-module.js>');
    process.exit(2);
  }
  const resolvedJs = path.resolve(target);
  const resolvedWasm = resolvedJs.replace(/\.js$/i, '.wasm');
  const mod = await import(pathToFileURL(resolvedJs).href);
  let exitCode = 0;
  const options = {
    huxeruiStorageKey: 'lib_nodeeditor_tests',
    noInitialRun: false,
    onExit(code) {
      exitCode = code;
    },
  };
  if (fs.existsSync(resolvedWasm)) {
    options.wasmBinary = fs.readFileSync(resolvedWasm);
  }
  const instance = await mod.default(options);
  if (typeof instance.callMain === 'function' && exitCode === 0) {
    exitCode = instance.callMain([]) || 0;
  }
  process.exit(exitCode);
}

main().catch((err) => {
  console.error(err);
  process.exit(1);
});
