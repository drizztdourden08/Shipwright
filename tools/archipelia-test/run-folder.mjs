// Builds the throw-away run folder SoH is started in.
//
// SoH 9.x (Windows, portable build) takes its application directory from the working directory: Context::GetAppDirectoryPath
// returns "." unless NON_PORTABLE is defined, and the bundle path is the folder of soh.exe. So the config
// (shipofharkinian.json), oot.o2r, saves and logs all live in the folder the process is started in. Starting soh.exe
// with the run folder as its working directory therefore never touches the user's real SoH folder or config.
// SHIP_HOME is only read on Linux and macOS, the harness sets it anyway.
import { copyFileSync, cpSync, existsSync, mkdirSync, rmSync, statSync, writeFileSync } from 'node:fs';
import { dirname, join, resolve } from 'node:path';
import { log } from './proc.mjs';

const SKIP = /\.(pdb|lib|exp|ilk|iobj|ipdb|obj)$/i;

// soh.o2r is a build product next to the project, not always next to the exe
const findSohO2r = (build, given) => {
  if (given) return given;
  const beside = join(build, 'soh.o2r');
  if (existsSync(beside)) return beside;
  let dir = resolve(build);
  for (let depth = 0; depth < 5; depth += 1) {
    const candidate = join(dir, 'build', 'x64', 'soh', 'soh.o2r');
    if (existsSync(candidate)) return candidate;
    const parent = dirname(dir);
    if (parent === dir) break;
    dir = parent;
  }
  return null;
};

// `window` ({width, height}, optional) sets the start size and turns ImGui's multi-viewports off, so every Archipelia
// window is drawn inside the game window (a capture reads only that window's frame).
export const prepareRunFolder = ({ build, work, romO2r, sohO2r, window }) => {
  const exe = join(build, 'soh.exe');
  if (!existsSync(exe)) throw new Error(`no soh.exe in ${build}`);
  if (!existsSync(romO2r)) throw new Error(`the ROM archive ${romO2r} does not exist (pass --rom-o2r)`);
  const run = join(work, 'run');
  rmSync(run, { recursive: true, force: true, maxRetries: 5, retryDelay: 300 });
  mkdirSync(run, { recursive: true });

  // everything the build folder holds (exe, archipelia/, networking/, assets/, DLLs), minus debug/link files
  cpSync(build, run, { recursive: true, filter: (source) => !SKIP.test(source) });

  if (!existsSync(join(run, 'soh.o2r'))) {
    const found = findSohO2r(build, sohO2r);
    if (!found || !existsSync(found)) throw new Error('soh.o2r was not found beside soh.exe or under build/x64/soh (pass --soh-o2r)');
    copyFileSync(found, join(run, 'soh.o2r'));
    log(`soh.o2r copied from ${found}`);
  }

  // the user's ROM archive: copied, never modified
  copyFileSync(romO2r, join(run, 'oot.o2r'));

  // a fresh config; SoH writes the rest of its defaults on first start
  const config = window
    ? { Window: { Width: window.width, Height: window.height }, CVars: { gSettings: { EnableMultiViewports: 0 } } }
    : { Window: { Width: 640, Height: 480 } };
  writeFileSync(join(run, 'shipofharkinian.json'), JSON.stringify(config, null, 2));

  log(`run folder ${run} ready (${Math.round(statSync(join(run, 'soh.exe')).size / 1048576)} MB exe)`);
  return { run, exe: join(run, 'soh.exe') };
};
