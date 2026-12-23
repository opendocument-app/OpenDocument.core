// Writes the Java API to .api/java.json, through a doclet. Needs a JDK of 21 or
// newer, from JAVA_HOME or the PATH.

import { spawnSync } from "node:child_process";
import { globSync, mkdirSync, mkdtempSync, rmSync } from "node:fs";
import { tmpdir } from "node:os";
import path from "node:path";

const work = mkdtempSync(path.join(tmpdir(), "odr-java-"));
process.on("exit", () => rmSync(work, { recursive: true, force: true }));

function run(tool, ...options) {
  const command = process.env.JAVA_HOME
    ? path.join(process.env.JAVA_HOME, "bin", tool)
    : tool;
  const env = {
    ...process.env,
    ODR_API_OUTPUT: path.resolve(".api/java.json"),
  };
  const { status, error } = spawnSync(command, options, {
    stdio: "inherit",
    env,
  });
  if (error) throw error;
  if (status !== 0) process.exit(status ?? 1);
}

mkdirSync(".api", { recursive: true });
run("javac", "-d", work, "scripts/ApiDoclet.java");
// a doclet of its own does not check the comments
run(
  "javac",
  "-Xdoclint:all/protected,-missing",
  "-Werror",
  "-proc:none",
  "--release",
  "17",
  "-encoding",
  "UTF-8",
  "-d",
  path.join(work, "checked"),
  ...globSync("../../jni/java/**/*.java"),
);
run(
  "javadoc",
  "-quiet",
  "-doclet",
  "ApiDoclet",
  "-docletpath",
  work,
  "--source-path",
  "../../jni/java",
  "-subpackages",
  "app.opendocument.core",
  "--release",
  "17",
  "-encoding",
  "UTF-8",
);
