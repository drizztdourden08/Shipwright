// SoH on a hidden desktop plus the file contract of docs/archipelia/AUTOTEST.md (config, result.json, command.json).
import { spawn } from 'node:child_process';
import { existsSync, readFileSync, renameSync, rmSync, writeFileSync } from 'node:fs';
import { dirname, join } from 'node:path';
import { fileURLToPath } from 'node:url';
import { elapsed, isAlive, killTree, log, onCleanup, sleep, track, untrack } from './proc.mjs';

const HERE = dirname(fileURLToPath(import.meta.url));
const LAUNCHER = join(HERE, 'hidden-desktop.ps1');

export const writeAtomic = (file, text) => {
  const temp = `${file}.tmp`;
  writeFileSync(temp, text);
  renameSync(temp, file);
};

// Starts soh.exe on its own hidden desktop. Returns { pid, exited } where exited resolves with the exit code.
export const launchHidden = async ({ exe, cwd, env, logFile }) => {
  const args = ['-NoProfile', '-NonInteractive', '-ExecutionPolicy', 'Bypass', '-File', LAUNCHER, '-Exe', exe, '-WorkDir', cwd, '-Desktop', `ArchipeliaTest${process.pid}`];
  const wrapper = spawn('powershell.exe', args, { env, stdio: ['ignore', 'pipe', 'pipe'], windowsHide: true });
  track(wrapper.pid);
  let pid = null;
  let exitCode = null;
  let failure = null;
  const output = [];
  const take = (chunk) => {
    for (const line of chunk.toString('utf8').split(/\r?\n/).filter((entry) => entry !== '')) {
      output.push(line);
      const pidMatch = line.match(/^PID (\d+)/);
      const exitMatch = line.match(/^EXIT (-?\d+)/);
      if (pidMatch) pid = Number(pidMatch[1]);
      else if (exitMatch) exitCode = Number(exitMatch[1]);
      else if (line.startsWith('ERROR ')) failure = line.slice(6);
    }
    try { writeFileSync(logFile, `${output.join('\n')}\n`); } catch { /* best effort */ }
  };
  wrapper.stdout.on('data', take);
  wrapper.stderr.on('data', take);
  const wrapperExited = new Promise((resolve) => wrapper.once('exit', resolve));
  const exited = wrapperExited.then(() => { untrack(wrapper.pid); return exitCode; });

  const deadline = Date.now() + 30000;
  while (pid === null && failure === null && Date.now() < deadline) await sleep(100);
  if (pid === null) {
    killTree(wrapper.pid);
    throw new Error(`the hidden desktop launcher gave no pid: ${failure ?? output.join(' | ') ?? 'timeout'}`);
  }
  track(pid);
  log(`soh.exe started on a hidden desktop, pid ${pid}`);
  const stop = async () => {
    if (pid !== null && isAlive(pid)) killTree(pid);
    await Promise.race([exited, sleep(10000)]);
    killTree(wrapper.pid); // closes the job object and the desktop if the wrapper is still around
    untrack(pid);
  };
  onCleanup('soh.exe', stop);
  return { pid, exited, stop, hasEnded: () => !isAlive(pid) };
};

export const writeConfig = (file, config) => writeAtomic(file, JSON.stringify(config, null, 2));

export const readJson = (file) => {
  try { return JSON.parse(readFileSync(file, 'utf8')); } catch { return null; }
};

// Polls result.json once per second. `done(result)` returns a value (not undefined) to finish.
// Stage changes are logged with their time. Throws on failed, on SoH exiting, and on the hard timeout.
export class ResultWatcher {
  constructor({ resultPath, game, hardDeadline }) {
    this.resultPath = resultPath;
    this.game = game;
    this.hardDeadline = hardDeadline;
    this.last = null;
    this.stage = null;
    this.stageTimes = []; // { stage, at, seconds }
  }

  #observe(result) {
    this.last = result;
    if (result.stage !== this.stage) {
      this.stage = result.stage;
      this.stageTimes.push({ stage: result.stage, at: Date.now() });
      log(`stage ${result.stage}${result.lobbyPhase ? ` (lobby ${result.lobbyPhase})` : ''}${result.apStatus ? ` (ap ${result.apStatus})` : ''}`);
    }
  }

  // waits until `until(result)` is truthy; label names the wait in errors. `probe` (optional) is an async function run
  // every `probeEverySeconds` while waiting; it throws to end the wait early (a failure SoH cannot report by itself,
  // for example the lobby server's generation failing).
  async waitFor(label, until, limitSeconds, { probe, probeEverySeconds = 3 } = {}) {
    const limit = Math.min(this.hardDeadline, Date.now() + (limitSeconds ?? 1e9) * 1000);
    let probedAt = 0;
    for (;;) {
      if (probe && Date.now() - probedAt >= probeEverySeconds * 1000) {
        probedAt = Date.now();
        await probe();
      }
      const result = readJson(this.resultPath);
      if (result) {
        this.#observe(result);
        if (until(result)) return result;
        if (result.stage === 'failed') throw new Error(`SoH reported failure while waiting for ${label}: ${result.error ?? 'no error text'}`);
      }
      if (this.game.hasEnded()) {
        // one last read: SoH may have written the final state just before exiting
        const final = readJson(this.resultPath);
        if (final) { this.#observe(final); if (until(final)) return final; }
        throw new Error(`soh.exe exited while waiting for ${label} (last stage ${this.stage ?? 'none'}${this.last?.error ? `, error ${this.last.error}` : ''})`);
      }
      if (Date.now() > limit) {
        const hard = limit === this.hardDeadline;
        throw new Error(`${hard ? 'hard timeout' : 'timeout'} waiting for ${label} (last stage ${this.stage ?? 'none'}, ${elapsed()} s into the run)`);
      }
      await sleep(1000);
    }
  }

  // seconds spent from the start of each stage to the start of the next
  timings(endAt = Date.now()) {
    return this.stageTimes.map((entry, index) => ({
      stage: entry.stage,
      seconds: ((this.stageTimes[index + 1]?.at ?? endAt) - entry.at) / 1000,
    }));
  }
}

export const sendCommand = (commandPath, command) => {
  writeAtomic(commandPath, JSON.stringify(command));
  log(`command written: ${JSON.stringify(command)}`);
};

// Writes a command and waits until SoH has taken it (it deletes the file after acting, polled once per second).
export const sendCommandAndWait = async (commandPath, command, limitSeconds = 20) => {
  sendCommand(commandPath, command);
  const end = Date.now() + limitSeconds * 1000;
  while (existsSync(commandPath)) {
    if (Date.now() > end) throw new Error(`SoH did not take the command ${JSON.stringify(command)} in ${limitSeconds} s`);
    await sleep(250);
  }
};

export const removeIfPresent = (file) => rmSync(file, { force: true });

// The "capture" command: SoH shows `page` (options|lobby|server|console|hints), grabs the rendered frame and writes it
// as a PNG to `path`. `lobbyConnect` ("auto" | "manual", menu pages): the Connect column's draft on Local, for the capture only.
// Resolves with SoH's entry from result.captures ({page, path, ok, panel, width, height, error}).
export const captureCommand = async ({ watcher, commandPath, resultPath, page, path, lobbyConnect, limitSeconds = 30 }) => {
  const norm = (text) => String(text ?? '').replaceAll('\\', '/').toLowerCase();
  const want = norm(path);
  const mine = (result) => (result?.captures ?? []).filter((entry) => norm(entry.path) === want);
  const before = mine(readJson(resultPath)).length;
  await sendCommandAndWait(commandPath, { cmd: 'capture', page, path: path.replaceAll('\\', '/'), ...(lobbyConnect ? { lobbyConnect } : {}) });
  const result = await watcher.waitFor(`capture of ${page}`, (r) => mine(r).length > before, limitSeconds + (lobbyConnect === 'auto' ? 15 : 0));
  return mine(result).at(-1);
};
