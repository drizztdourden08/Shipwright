// What the harness proves after the item receipt (docs/archipelia/AUTOTEST.md, "Commands"): check out, DeathLink out
// and in, goal. SoH does each thing through the commands check / die / goal; the tracker client (tracker.mjs) sees the
// effect on the server. Every step throws on failure with a sentence that says what was missing.
import { sendCommandAndWait } from './game.mjs';
import { log, sleep } from './proc.mjs';
import { CLIENT_STATUS_GOAL } from './tracker.mjs';

const ECHO_WATCH_MS = 4000; // how long after an incoming death a bounce of the slot would still show up

export const runExtras = async ({ watcher, commandPath, tracker, slot, hardDeadline, phase }) => {
  const notes = [];
  const limit = () => Math.max(30, Math.min(120, (hardDeadline - Date.now()) / 1000));
  // waits for a result.json condition; an action error from SoH ends the wait at once
  const until = (label, test) => watcher.waitFor(label, (result) => {
    if (result.actionError) throw new Error(`SoH could not do the action: ${result.actionError}`);
    return test(result);
  }, limit());

  await phase('check out', async () => {
    const before = tracker.checkedNames();
    await sendCommandAndWait(commandPath, { cmd: 'check' });
    const { checkCollected: name } = await until('a collected check', (result) => result.checkCollected);
    if (before.includes(name)) throw new Error(`"${name}" was already checked on the server before the test, nothing was proven`);
    await until(`"${name}" in checksSentNames`, (result) => result.checksSentNames?.includes(name));
    await tracker.waitFor(`"${name}" checked on the server`, () => tracker.checkedNames().includes(name), 30);
    notes.push(`check out: "${name}" collected in game, sent, and checked on the server`);
  });

  await phase('deathlink out', async () => {
    const since = Date.now();
    await sendCommandAndWait(commandPath, { cmd: 'die' });
    await until('Link killed', (result) => result.deathKilled);
    const bounce = await tracker.waitFor('a DeathLink bounce from the slot', () => tracker.bouncesSince(since, 'DeathLink', slot)[0], 30);
    notes.push(`deathlink out: Bounce seen by the tracker (cause "${bounce.data.cause ?? ''}")`);
    await until('Link alive again', (result) => result.deathKilled && result.dying === false);
    await sleep(3000); // the scene reloads after the game over; the next death must find Link free
  });

  await phase('deathlink in', async () => {
    const since = Date.now();
    const sender = 'e2e-harness';
    if (watcher.last?.deathReceived) throw new Error('SoH reported a received death before the harness sent one');
    tracker.sendBounce(['DeathLink'], { time: since / 1000, source: sender, cause: 'e2e-harness test death' });
    await until('the DeathLink applied in game', (result) => result.deathReceived && result.deathApplied);
    await sleep(ECHO_WATCH_MS);
    // Echo guard: the death that came in must not go out again. Our own bounce comes back to us too (same tag), it has
    // another source and is ignored here.
    const echoes = tracker.bouncesSince(since, 'DeathLink', slot);
    if (echoes.length > 0) throw new Error(`echo: SoH sent ${echoes.length} DeathLink bounce(s) after the incoming one`);
    notes.push(`deathlink in: death received from "${sender}", applied in game, no echo within ${ECHO_WATCH_MS / 1000} s`);
  });

  await phase('goal', async () => {
    await sendCommandAndWait(commandPath, { cmd: 'goal' });
    await until('the goal triggered', (result) => result.goalTriggered);
    const status = await tracker.waitFor(`client status ${CLIENT_STATUS_GOAL} (goal)`, async () => {
      const value = await tracker.clientStatus();
      return value === CLIENT_STATUS_GOAL ? value : tracker.goalLines > 0 ? CLIENT_STATUS_GOAL : null;
    }, 30);
    notes.push(`goal: ClientStatus ${status} on the server`);
  });

  for (const note of notes) log(note);
  return notes;
};
