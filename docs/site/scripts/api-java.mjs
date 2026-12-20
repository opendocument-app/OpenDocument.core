// Writes the Java reference to public/java. Needs a JDK, from JAVA_HOME or the PATH.

import { spawnSync } from 'node:child_process';
import { mkdirSync } from 'node:fs';
import path from 'node:path';

const javadoc = process.env.JAVA_HOME
  ? path.join(process.env.JAVA_HOME, 'bin/javadoc')
  : 'javadoc';
const version = process.env.ODR_DOCS_VERSION ?? '';

mkdirSync('public', { recursive: true });
const { status, error } = spawnSync(
  javadoc,
  [
    '-quiet',
    '-d', 'public/java',
    '--source-path', '../../jni/java',
    '-subpackages', 'app.opendocument.core',
    '--release', '17',
    '-encoding', 'UTF-8',
    '-notimestamp',
    '-windowtitle', 'OpenDocument.core for Java and Android',
    '-doctitle', `OpenDocument.core for Java and Android ${version}`,
    '-link', 'https://docs.oracle.com/en/java/javase/17/docs/api/',
    '-Xdoclint:all,-missing',
    '-Werror',
  ],
  { stdio: 'inherit' },
);
if (error) throw error;
process.exit(status ?? 1);
