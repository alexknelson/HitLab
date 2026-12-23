// The browser's flight model must match the C++ one. Run after scripts/make-app.sh.
import { execFileSync } from 'node:child_process';
import { flight } from '../web/flight.js';

const cli = new URL('../build/hitlab-cli', import.meta.url).pathname;
let worst = 0;
for (const mph of [30, 60, 100]) for (const launch of [-10, 5, 28, 50]) for (const spray of [-30, 0, 20]) {
  const native = JSON.parse(execFileSync(cli, ['flight', mph, launch, spray].map(String)));
  const web = flight(mph, launch, spray);
  for (const k of ['carry', 'total']) worst = Math.max(worst, Math.abs(native[k] - web[k]));
}
console.log(`largest difference ${worst.toFixed(4)} ft`);
process.exit(worst < 0.1 ? 0 : 1);
