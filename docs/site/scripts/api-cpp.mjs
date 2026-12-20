// Writes the C++ reference to public/cpp. Needs doxygen on the PATH.

import { spawnSync } from 'node:child_process';
import { mkdirSync } from 'node:fs';

mkdirSync('public', { recursive: true });
const { status, error } = spawnSync('doxygen', ['doxygen/Doxyfile'], {
  stdio: 'inherit',
  env: { ODR_DOCS_VERSION: '', ...process.env },
});
if (error) throw error;
process.exit(status ?? 1);
