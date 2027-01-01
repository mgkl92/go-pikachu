#!/usr/bin/env node
// Build the shared Cocos Creator 3.8.6 project for a platform app.
// Set COCOS_CREATOR_BIN when the Creator CLI is not in its default location.
import { spawnSync } from 'node:child_process';
import { existsSync, mkdirSync, readFileSync, writeFileSync } from 'node:fs';
import { dirname, join, resolve } from 'node:path';
import { fileURLToPath } from 'node:url';

const root = resolve(dirname(fileURLToPath(import.meta.url)), '..');
const creatorVersion = '3.8.6';
const platforms = { web: 'web-mobile', android: 'android', minigame: 'wechatgame' };
const sceneUuid = '7a3c2b9e-1f4d-4e8a-9b6c-2d5f7a8b9c0d';

function readJson(relativePath) {
  return JSON.parse(readFileSync(join(root, relativePath), 'utf8'));
}

function verifyProject() {
  const manifest = readJson('package.json');
  if (manifest.creator?.version !== creatorVersion) {
    throw new Error(`package.json must pin Cocos Creator ${creatorVersion}`);
  }
  for (const relativePath of ['assets/scenes/main.scene', 'settings/v2/packages/project.json']) {
    if (!existsSync(join(root, relativePath))) {
      throw new Error(`missing required file: ${relativePath}`);
    }
  }
  for (const [app, platform] of Object.entries(platforms)) {
    const config = readJson(`apps/${app}/build.json`);
    if (config.platform !== platform || config.startScene !== sceneUuid) {
      throw new Error(`apps/${app}/build.json must target ${platform} and ${sceneUuid}`);
    }
    const android = config.packages?.android;
    if (
      app === 'android' &&
      (android?.packageName !== 'com.mkgl.pkqgo' || android?.orientation?.portrait !== true)
    ) {
      throw new Error('apps/android/build.json must set com.mkgl.pkqgo in portrait orientation');
    }
  }
}

function resolveBuildConfig(app) {
  const sourcePath = join(root, 'apps', app, 'build.json');
  if (app !== 'android') return sourcePath;
  const config = readJson(`apps/${app}/build.json`);
  const android = { ...config.packages?.android };
  const sdkPath = process.env.ANDROID_SDK_ROOT ?? process.env.ANDROID_HOME;
  const ndkPath =
    process.env.ANDROID_NDK_ROOT ?? process.env.NDK_ROOT ?? process.env.ANDROID_NDK_HOME;
  const { JAVA_HOME: javaHome } = process.env;
  if (android.sdkPath === undefined && sdkPath !== undefined) android.sdkPath = sdkPath;
  if (android.ndkPath === undefined && ndkPath !== undefined) android.ndkPath = ndkPath;
  if (android.javaHome === undefined && javaHome !== undefined) android.javaHome = javaHome;
  config.packages = { ...config.packages, android };
  const generatedPath = join(root, 'temp', `build-${app}.json`);
  mkdirSync(dirname(generatedPath), { recursive: true });
  writeFileSync(generatedPath, `${JSON.stringify(config, null, 2)}\n`);
  return generatedPath;
}

function findCreatorBinary() {
  const candidates = [
    process.env.COCOS_CREATOR_BIN,
    `/Applications/Cocos/Creator/${creatorVersion}/CocosCreator.app/Contents/MacOS/CocosCreator`,
    `/opt/CocosCreator/${creatorVersion}/CocosCreator`,
  ].filter((candidate) => candidate !== undefined && existsSync(candidate));
  if (candidates.length === 0) {
    throw new Error(`Cocos Creator ${creatorVersion} CLI not found; set COCOS_CREATOR_BIN`);
  }
  return candidates[0];
}
const args = process.argv.slice(2);
const checkOnly = args.includes('--check');
const targets = args.filter((arg) => Object.hasOwn(platforms, arg));
if (!checkOnly && (targets.length === 0 || targets.length !== args.length)) {
  console.error('usage: cocos-build.mjs <web|android|minigame>... | --check');
  process.exit(2);
}
try {
  verifyProject();
  if (checkOnly) {
    console.log(`project check ok: ${Object.keys(platforms).join(', ')}`);
    process.exit(0);
  }
  const binary = findCreatorBinary();
  for (const app of targets) {
    const configPath = resolveBuildConfig(app);
    const result = spawnSync(binary, ['--project', root, '--build', `configPath=${configPath}`], {
      stdio: 'inherit',
    });
    if (result.error !== undefined) throw result.error;
    if (result.status !== 0 && result.status !== 36) process.exit(result.status ?? 1);
  }
} catch (error) {
  console.error(error instanceof Error ? error.message : String(error));
  process.exit(1);
}
