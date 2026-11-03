// Server mode: a plain Archipelago 0.6.7 MultiServer on a pre-generated seed, with stdin kept open for console commands.
import { existsSync, mkdirSync, writeFileSync } from 'node:fs';
import { join } from 'node:path';
import { log, onCleanup, spawnLogged } from './proc.mjs';

export const startRoom = async ({ engineDir, apDir, seedZip, work, logDir, port, host = '127.0.0.1' }) => {
  const python = join(engineDir, 'python', 'python.exe');
  const multiServer = join(apDir, 'MultiServer.py');
  for (const path of [python, multiServer, seedZip]) {
    if (!existsSync(path)) throw new Error(`server mode needs ${path}`);
  }
  const cwd = join(work, 'room');
  mkdirSync(cwd, { recursive: true });
  // same as the Archipelia local host: an explicit, password-less host.yaml in the room's folder
  writeFileSync(join(cwd, 'host.yaml'), 'server_options:\n  password: null\n');
  const room = spawnLogged({
    name: 'multiserver', file: join(logDir, 'multiserver.log'), cmd: python,
    args: ['-X', 'utf8', multiServer, seedZip, '--host', host, '--port', String(port), '--disable_save'],
    cwd, keepStdin: true,
    env: { ...process.env, SKIP_REQUIREMENTS_UPDATE: '1', PYTHONUNBUFFERED: '1', PYTHONUTF8: '1' },
  });
  onCleanup('multiserver', () => stopRoom(room));
  await room.waitFor(/Hosting game at \S+:\d+/, 120000);
  log(`multiserver hosting on ${host}:${port}`);
  return room;
};

// one console line, such as "/send SoH1 Progressive Hookshot"
export const roomCommand = (room, line) => {
  if (!room.child.stdin?.writable) throw new Error('the MultiServer stdin is closed');
  room.child.stdin.write(`${line}\n`);
};

export const stopRoom = async (room) => {
  if (room.hasEnded()) return;
  try { room.child.stdin?.write('/exit\n'); } catch { /* the pipe is gone */ }
  await Promise.race([room.exited, new Promise((resolve) => setTimeout(resolve, 5000))]);
  if (!room.hasEnded()) await room.kill();
};
