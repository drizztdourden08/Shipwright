// Checks of the two autotest-only proofs against SoH's result.json (docs/archipelia/AUTOTEST.md, "Config").
//   --file-select human   board I-9 AC4: the file was made through File Select with controller presses only
//   --import-yaml <file>  board I-13 AC3: the template YAML went through ParsePlayerYaml into the Options state
// Returns note lines for the summary; throws with a clear message when a proof did not hold.

export const checkProofs = (result, { fileSelect, importYaml }) => {
  const notes = [];
  if (fileSelect === 'human') {
    const problems = [];
    if (result?.fileSelectPath !== 'human') problems.push(`fileSelectPath is ${JSON.stringify(result?.fileSelectPath)}`);
    if (result?.fileCreated !== true) problems.push('fileCreated is not true');
    if (result?.questType !== 'randomizer') problems.push(`questType is ${JSON.stringify(result?.questType)}`);
    if (result?.apBound !== true) problems.push('apBound is not true (the file is not bound to the AP seed)');
    if (problems.length) throw new Error(`human File Select proof failed: ${problems.join('; ')}`);
    notes.push(`file select: human path, ${result.fileSelectPresses} presses, stages ${(result.fileSelectStages ?? []).join(' > ')}, quest ${result.questType}, bound`);
  }
  if (importYaml) {
    const entry = result?.importYaml;
    if (!entry) throw new Error('import YAML proof failed: result.json has no importYaml entry');
    if (entry.ok !== true || (entry.errors ?? []).length) throw new Error(`import YAML proof failed: ${(entry.errors ?? []).join('; ') || 'ok is not true'}`);
    notes.push(`import yaml: ok, ${entry.applied} options applied, ${(entry.skipped ?? []).length} skipped (slot "${entry.slot}", game "${entry.game}")`);
    for (const line of entry.skipped ?? []) notes.push(`  skipped: ${line}`);
  }
  return notes;
};
