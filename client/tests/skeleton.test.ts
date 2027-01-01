import { execFileSync } from 'node:child_process';
import { readFileSync } from 'node:fs';
import { fileURLToPath } from 'node:url';
import { describe, expect, it } from 'vitest';

const clientRoot = new URL('../', import.meta.url);
const expectedPlatforms = { web: 'web-mobile', android: 'android', minigame: 'wechatgame' };

interface PackageManifest {
  creator: { version: string };
}

interface BuildConfig {
  platform: string;
  outputName: string;
  startScene: string;
  packages?: {
    android?: {
      packageName?: string;
      orientation?: Record<string, boolean>;
    };
  };
}

interface ProjectSettings {
  general: { designResolution: { width: number; height: number } };
}

interface SceneEntry {
  __type__?: string;
  _string?: string;
}

function readText(relativePath: string): string {
  return readFileSync(new URL(relativePath, clientRoot), 'utf8');
}

function readJson(relativePath: string): unknown {
  return JSON.parse(readText(relativePath)) as unknown;
}

describe('client skeleton', () => {
  it('pins Cocos Creator and declares the workspace layout', () => {
    const manifest = readJson('package.json') as PackageManifest;
    expect(manifest.creator.version).toBe('3.8.6');
    const workspace = readText('pnpm-workspace.yaml');
    expect(workspace).toContain("'packages/*'");
    expect(workspace).toContain("'features/*'");
    expect(workspace).toContain("'apps/*'");
  });

  it('maps every app build config to the portrait placeholder scene', () => {
    const settings = readJson('settings/v2/packages/project.json') as ProjectSettings;
    expect(settings.general.designResolution).toMatchObject({ width: 640, height: 1222.5 });
    const scene = readJson('assets/scenes/main.scene') as SceneEntry[];
    const types = scene.map((entry) => entry.__type__);
    expect(types).toContain('cc.Canvas');
    expect(types).toContain('cc.Camera');
    const labels = scene
      .map((entry) => entry._string)
      .filter((value): value is string => typeof value === 'string');
    expect(labels).toContain('PKQGO Rebuild');
    for (const [app, platform] of Object.entries(expectedPlatforms)) {
      const config = readJson(`apps/${app}/build.json`) as BuildConfig;
      expect(config.platform).toBe(platform);
      expect(config.outputName).toBe(app);
      expect(config.startScene).toBe('7a3c2b9e-1f4d-4e8a-9b6c-2d5f7a8b9c0d');
      if (app === 'android') {
        expect(config.packages?.android?.packageName).toBe('com.mkgl.pkqgo');
        expect(config.packages?.android?.orientation?.portrait).toBe(true);
      }
    }
  });

  it('passes the project check command', () => {
    const script = fileURLToPath(new URL('scripts/cocos-build.mjs', clientRoot));
    expect(() => execFileSync(process.execPath, [script, '--check'])).not.toThrow();
  });
});
