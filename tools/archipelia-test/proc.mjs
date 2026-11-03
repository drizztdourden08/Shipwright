// Shared helpers of the Archipelia end-to-end harness: logging, child processes, ports, cleanup.
import { spawn, spawnSync } from 'node:child_process';
import { appendFileSync, createWriteStream, mkdirSync } from 'node:fs';
import net from 'node:net';
import { dirname } from 'node:path';

export const sleep = (ms) => new Promise((resolve) => setTimeout(resolve, ms));

// ---------------------------------------------------------------- logging

let logFile = null;
const started = Date.now();

export const setLogFile = (file) => {
  mkdirSync(dirname(file), { recursive: true });
  logFile = file;
};

export const elapsed = () => ((Date.now() - started) / 1000).toFixed(1);

export const log = (message) => {
  const line = `[${elapsed().padStart(6)}s] ${message}`;
  console.log(line);
  if (logFile) {
    try { appendFileSync(logFile, `${new Date().toISOString()} ${message}\n`); } catch { /* the console line is enough */ }
  }
};

// ---------------------------------------------------------------- processes that must not outlive the harness

const tracked = new Set();

export const killTree = (pid) => {
  if (!pid) return;
  spawnSync('taskkill', ['/PID', String(pid), '/T', '/F'], { stdio: 'ignore', windowsHide: true });
};

export const isAlive = (pid) => {
  try { process.kill(pid, 0); return true; } catch { return false; }
};

export const track = (pid) => { if (pid) tracked.add(pid); };
export const untrack = (pid) => { tracked.delete(pid); };

// last resort: if the harness dies, take every tracked process tree with it
process.on('exit', () => { for (const pid of tracked) killTree(pid); });

const cleanups = [];
export const onCleanup = (name, fn) => { cleanups.push({ name, fn }); };
export const runCleanups = async () => {
  while (cleanups.length > 0) {
    const { name, fn } = cleanups.pop();
    try { await fn(); } catch (error) { log(`cleanup ${name} failed: ${error instanceof Error ? error.message : String(error)}`); }
  }
};

// ---------------------------------------------------------------- ports

export const portIsFree = (port) => new Promise((resolve) => {
  const probe = net.createServer();
  probe.once('error', () => resolve(false));
  probe.listen(port, '127.0.0.1', () => probe.close(() => resolve(true)));
});

export const freePort = () => new Promise((resolve, reject) => {
  const probe = net.createServer();
  probe.once('error', reject);
  probe.listen(0, '127.0.0.1', () => {
    const { port } = probe.address();
    probe.close(() => resolve(port));
  });
});

// ---------------------------------------------------------------- a child process with a log file

// Starts a child whose output goes to `file` and into `lines`. stdin stays open when `keepStdin` is true.
export const spawnLogged = ({ name, file, cmd, args, cwd, env, keepStdin = false }) => {
  mkdirSync(dirname(file), { recursive: true });
  const sink = createWriteStream(file, { flags: 'a' });
  const child = spawn(cmd, args, { cwd, env, stdio: [keepStdin ? 'pipe' : 'ignore', 'pipe', 'pipe'], windowsHide: true });
  const lines = [];
  const watchers = [];
  let partial = '';
  const take = (chunk) => {
    sink.write(chunk);
    partial += chunk.toString('utf8');
    const parts = partial.split(/\r?\n/);
    partial = parts.pop();
    for (const line of parts) {
      lines.push(line);
      for (const watcher of [...watchers]) if (watcher.pattern.test(line)) watcher.done(line);
    }
  };
  child.stdout.on('data', take);
  child.stderr.on('data', take);
  child.stdin?.on('error', () => undefined);
  const exited = new Promise((resolve) => child.once('exit', (code, signal) => { sink.end(); untrack(child.pid); resolve({ code, signal }); }));
  child.once('error', (error) => log(`${name}: spawn error ${error.message}`));
  track(child.pid);
  let ended = false;
  void exited.then(() => { ended = true; });

  const waitFor = (pattern, ms) => new Promise((resolve, reject) => {
    const hit = lines.find((line) => pattern.test(line));
    if (hit !== undefined) return resolve(hit);
    const timer = setTimeout(() => reject(new Error(`${name}: no output line matched ${pattern} within ${ms} ms; last lines:\n${lines.slice(-15).join('\n')}`)), ms);
    watchers.push({ pattern, done: (line) => { clearTimeout(timer); resolve(line); } });
    void exited.then(({ code }) => { clearTimeout(timer); reject(new Error(`${name} exited with ${String(code)} before matching ${pattern}; last lines:\n${lines.slice(-15).join('\n')}`)); });
    return undefined;
  });

  // kills the whole tree (the lobby server owns a Python room)
  const kill = async () => {
    if (!ended) killTree(child.pid);
    await Promise.race([exited, sleep(10000)]);
  };

  return { name, child, pid: child.pid, lines, waitFor, exited, kill, hasEnded: () => ended };
};
