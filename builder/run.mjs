// node run.mjs TOOL.js ARGS...: a WebAssembly tool on this machine's files (tests of the page's tools).
import path from 'node:path';
import { createRequire } from 'node:module';
const [tool, ...args] = process.argv.slice(2);
const make = createRequire(import.meta.url)(path.resolve(tool));
const m = { print: console.log, printErr: console.error };
make(m);
for (const top of ['home', 'tmp', 'root']) {
  if (!m.FS.analyzePath('/' + top).exists) m.FS.mkdir('/' + top);
  m.FS.mount(m.NODEFS, { root: '/' + top }, '/' + top);
}
m.FS.chdir(process.cwd());
process.exitCode = m.callMain(args);
