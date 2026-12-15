import assert from 'node:assert/strict';
import { createHash } from 'node:crypto';
import {
  mkdirSync,
  mkdtempSync,
  renameSync,
  rmSync,
  writeFileSync,
} from 'node:fs';
import { tmpdir } from 'node:os';
import { dirname, join } from 'node:path';
import { spawnSync } from 'node:child_process';
import test from 'node:test';
import { fileURLToPath } from 'node:url';

const TEST_DIR = dirname(fileURLToPath(import.meta.url));
const VALIDATOR_PATH = join(TEST_DIR, 'validate-registry.mjs');
const TEMP_ROOTS = [];

function createRegistry() {
  const root = mkdtempSync(join(tmpdir(), 'sticky-registry-test-'));
  TEMP_ROOTS.push(root);
  mkdirSync(join(root, 'firmwares'), { recursive: true });
  mkdirSync(join(root, 'printables'), { recursive: true });
  mkdirSync(join(root, 'schemas'), { recursive: true });
  writeFileSync(join(root, 'schemas', 'firmware.schema.json'), '{}\n');
  writeFileSync(join(root, 'schemas', 'printable.schema.json'), '{}\n');
  return root;
}

function validPrintable(id) {
  return {
    schemaVersion: 1,
    id,
    name: 'Desk Stand',
    category: 'stand',
    summary: 'A printed desk stand for Sticky.',
    description: 'Holds reTerminal Sticky upright on a desk.',
    author: { name: 'Maker', url: 'https://www.printables.com/@maker' },
    download: {
      platform: 'Printables',
      url: 'https://www.printables.com/model/example',
      license: 'CC BY-SA 4.0',
    },
    preview: { image: 'assets/preview.jpg', alt: 'Desk Stand holding reTerminal Sticky' },
    tags: ['desk'],
  };
}

function writePrintable(root, printable) {
  const printableDir = join(root, 'printables', printable.id);
  mkdirSync(join(printableDir, 'assets'), { recursive: true });
  writeFileSync(join(printableDir, 'README.md'), '# Desk Stand\n');
  writeFileSync(join(printableDir, 'assets', 'preview.jpg'), Buffer.from([0xff, 0xd8, 0xff, 0xe0, 0x00, 0x10]));
  writeFileSync(join(printableDir, 'printable.json'), `${JSON.stringify(printable, null, 2)}\n`);
  return printableDir;
}

function validBase(id, mode) {
  return {
    schemaVersion: 1,
    id,
    name: 'Example Platform',
    group: 'community',
    catalogSection: 'platform',
    category: 'tools',
    mode,
    status: 'experimental',
    summary: 'A test integration for reTerminal Sticky.',
    description: 'This entry is generated in a temporary directory for validator regression tests.',
    author: {
      name: 'Example Team',
      url: 'https://github.com/example',
    },
    source: {
      url: 'https://github.com/example/platform',
      license: 'MIT',
    },
    support: {
      url: 'https://github.com/example/platform/issues',
    },
    documentationUrl: 'https://github.com/example/platform#readme',
    compatibility: {
      devices: ['reterminal-sticky'],
    },
    assets: {
      logo: 'assets/logo.svg',
      preview: 'assets/preview.webp',
      previewAlt: 'Example Platform running on reTerminal Sticky',
    },
    tags: ['test'],
  };
}

function writeIntegration(root, integration) {
  const integrationDir = join(root, 'firmwares', integration.id);
  mkdirSync(join(integrationDir, 'assets'), { recursive: true });
  writeFileSync(
    join(integrationDir, 'assets', 'logo.svg'),
    '<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 1 1"><path d="M0 0h1v1H0z"/></svg>\n',
  );
  writeFileSync(
    join(integrationDir, 'assets', 'preview.webp'),
    Buffer.concat([
      Buffer.from('RIFF', 'ascii'),
      Buffer.from([0x04, 0x00, 0x00, 0x00]),
      Buffer.from('WEBP', 'ascii'),
    ]),
  );
  writeFileSync(
    join(integrationDir, 'firmware.json'),
    `${JSON.stringify(integration, null, 2)}\n`,
  );
  return integrationDir;
}

function runValidator(root) {
  return spawnSync(process.execPath, [VALIDATOR_PATH], {
    encoding: 'utf8',
    env: {
      ...process.env,
      REGISTRY_ROOT: root,
    },
  });
}

test.after(() => {
  for (const root of TEMP_ROOTS) {
    rmSync(root, { recursive: true, force: true });
  }
});

test('accepts an empty production registry', () => {
  const root = createRegistry();
  const result = runValidator(root);

  assert.equal(result.status, 0);
  assert.match(result.stdout, /Registry validation passed \(0 firmware\(s\), 0 printable\(s\)\)\./);
});

test('points an entry left in the earlier directory layout at its current location', () => {
  const root = createRegistry();
  mkdirSync(join(root, 'integrations', 'inx-pro'), { recursive: true });
  writeFileSync(join(root, 'integrations', 'inx-pro', 'integration.json'), '{}\n');

  const result = runValidator(root);

  assert.equal(result.status, 1);
  assert.match(result.stderr, /integrations: entries belong in firmwares\/ with their metadata in firmware\.json/);
});

test('accepts an integration without an optional logo', () => {
  const root = createRegistry();
  const integration = validBase('preview-only', 'external');
  delete integration.assets.logo;
  integration.external = {
    label: 'Open official tool',
    url: 'https://example.com/tool',
    description: 'Continue in the maintained upstream tool.',
  };
  writeIntegration(root, integration);

  const result = runValidator(root);

  assert.equal(result.status, 0);
  assert.match(result.stdout, /Registry validation passed \(1 firmware\(s\), 0 printable\(s\)\)\./);
});

test('requires TRMNL preview artwork to use the official logo asset', () => {
  const root = createRegistry();
  const integration = validBase('trmnl', 'external');
  integration.external = {
    label: 'Open official tool',
    url: 'https://example.com/tool',
    description: 'Continue in the maintained upstream tool.',
  };
  writeIntegration(root, integration);

  const result = runValidator(root);

  assert.equal(result.status, 1);
  assert.match(result.stderr, /must use the same official TRMNL logo path for logo and preview/);
});

test('accepts plain-text author and optional source attribution', () => {
  const root = createRegistry();
  const integration = validBase('plain-attribution', 'external');
  delete integration.author.url;
  integration.origin = {
    name: 'Example Community',
  };
  integration.external = {
    label: 'Open official tool',
    url: 'https://example.com/tool',
    description: 'Continue in the maintained upstream tool.',
  };
  writeIntegration(root, integration);

  const result = runValidator(root);

  assert.equal(result.status, 0);
  assert.match(result.stdout, /Registry validation passed \(1 firmware\(s\), 0 printable\(s\)\)\./);
});

test('accepts a firmware-only partner integration without author attribution', () => {
  const root = createRegistry();
  const integration = validBase('partner-firmware', 'flash');
  integration.group = 'partner';
  delete integration.author;
  integration.flash = {
    versions: [{
      version: '1.0.0',
      channel: 'stable',
      manifestPath: 'firmware/1.0.0/manifest.json',
    }],
  };
  const integrationDir = writeIntegration(root, integration);
  writeFileSync(join(integrationDir, 'README.md'), '# Partner Firmware\n');
  mkdirSync(join(integrationDir, 'firmware', '1.0.0'), { recursive: true });
  const binary = Buffer.from([0xe9, 0x01, 0x02, 0x03]);
  const sha256 = createHash('sha256').update(binary).digest('hex');
  writeFileSync(join(integrationDir, 'firmware', '1.0.0', 'firmware.bin'), binary);
  writeFileSync(
    join(integrationDir, 'firmware', '1.0.0', 'manifest.json'),
    `${JSON.stringify({
      name: 'Partner Firmware',
      version: '1.0.0',
      flashSize: '16MB',
      builds: [{
        chipFamily: 'ESP32-S3',
        parts: [{ path: 'firmware.bin', offset: 0, size: binary.length, sha256 }],
      }],
    }, null, 2)}\n`,
  );

  const result = runValidator(root);

  assert.equal(result.status, 0, result.stderr);
});

test('accepts repository-backed Sticky official firmware with Release-backed history', () => {
  const root = createRegistry();
  const integration = validBase('sticky-factory', 'flash');
  integration.group = 'official';
  integration.catalogSection = 'official';
  delete integration.source.license;
  integration.flash = {
    versions: [
      {
        version: '1.1.0',
        channel: 'stable',
        manifestPath: 'firmware/1.1.0/manifest.json',
      },
      {
        version: '1.0.1',
        channel: 'stable',
        manifestUrl: 'https://github.com/example/registry/releases/download/v1.0.1/manifest.json',
        manifestSha256: 'a'.repeat(64),
        releaseUrl: 'https://github.com/example/registry/releases/tag/v1.0.1',
      },
    ],
  };
  const integrationDir = writeIntegration(root, integration);
  writeFileSync(join(integrationDir, 'README.md'), '# Sticky Official Firmware\n');
  mkdirSync(join(integrationDir, 'firmware', '1.1.0'), { recursive: true });
  const binary = Buffer.from([0xe9, 0x01, 0x02, 0x03]);
  const sha256 = createHash('sha256').update(binary).digest('hex');
  writeFileSync(join(integrationDir, 'firmware', '1.1.0', 'firmware.bin'), binary);
  writeFileSync(
    join(integrationDir, 'firmware', '1.1.0', 'manifest.json'),
    `${JSON.stringify({
      name: 'Sticky Official Firmware',
      version: '1.1.0',
      flashSize: '32MB',
      builds: [{
        chipFamily: 'ESP32-S3',
        parts: [{ path: 'firmware.bin', offset: 0, size: binary.length, sha256 }],
      }],
    }, null, 2)}\n`,
  );

  const result = runValidator(root);

  assert.equal(result.status, 0, result.stderr);
});

test('requires the newest Sticky official firmware to use its version directory', () => {
  const root = createRegistry();
  const integration = validBase('sticky-factory', 'flash');
  integration.group = 'official';
  integration.catalogSection = 'official';
  delete integration.source.license;
  integration.flash = {
    versions: [{
      version: '1.1.0',
      channel: 'stable',
      manifestUrl: 'https://github.com/example/registry/releases/download/v1.1.0/manifest.json',
      manifestSha256: 'b'.repeat(64),
      releaseUrl: 'https://github.com/example/registry/releases/tag/v1.1.0',
    }],
  };
  const integrationDir = writeIntegration(root, integration);
  writeFileSync(join(integrationDir, 'README.md'), '# Sticky Official Firmware\n');

  const result = runValidator(root);

  assert.equal(result.status, 1);
  assert.match(
    result.stderr,
    /must be "firmware\/1\.1\.0\/manifest\.json" for the newest Sticky official firmware/,
  );
});

test('requires author attribution for community firmware', () => {
  const root = createRegistry();
  const integration = validBase('community-without-author', 'external');
  delete integration.author;
  integration.external = {
    label: 'Open community tool',
    url: 'https://example.com/tool',
    description: 'Continue in the community tool.',
  };
  writeIntegration(root, integration);

  const result = runValidator(root);

  assert.equal(result.status, 1);
  assert.match(result.stderr, /author: is required for community firmware/);
});

test('rejects source attribution without a name', () => {
  const root = createRegistry();
  const integration = validBase('unnamed-origin', 'external');
  integration.origin = {
    url: 'https://example.com/community',
  };
  integration.external = {
    label: 'Open official tool',
    url: 'https://example.com/tool',
    description: 'Continue in the maintained upstream tool.',
  };
  writeIntegration(root, integration);

  const result = runValidator(root);

  assert.equal(result.status, 1);
  assert.match(result.stderr, /origin: missing required field "name"/);
});

test('accepts a valid external integration', () => {
  const root = createRegistry();
  const integration = validBase('external-platform', 'external');
  integration.external = {
    label: 'Open official tool',
    url: 'https://example.com/tool',
    description: 'Continue in the maintained upstream tool.',
  };
  writeIntegration(root, integration);

  const result = runValidator(root);

  assert.equal(result.status, 0);
  assert.match(result.stdout, /Registry validation passed \(1 firmware\(s\), 0 printable\(s\)\)\./);
});

test('rejects an unsafe ESP-IDF Docker tag', () => {
  const root = createRegistry();
  const integration = validBase('unsafe-idf-tag', 'external');
  integration.source.path = 'source';
  integration.build = {
    system: 'esp-idf',
    version: 'v5.4;echo',
    target: 'esp32s3',
    projectPath: 'source',
  };
  integration.external = {
    label: 'Open official tool',
    url: 'https://example.com/tool',
    description: 'Continue in the maintained upstream tool.',
  };
  const integrationDir = writeIntegration(root, integration);
  mkdirSync(join(integrationDir, 'source'), { recursive: true });
  writeFileSync(join(integrationDir, 'source', 'CMakeLists.txt'), 'project(example)\n');

  const result = runValidator(root);

  assert.equal(result.status, 1);
  assert.match(result.stderr, /build\.version: has an invalid format/);
});

// Writes an external entry whose only interesting part is its build block.
// 写入一个只为验证 build 段落而存在的 external 条目。
function writeBuildIntegration(root, id, build, markerFile) {
  const integration = validBase(id, 'external');
  integration.source.path = 'source';
  integration.build = build;
  integration.external = {
    label: 'Open official tool',
    url: 'https://example.com/tool',
    description: 'Continue in the maintained upstream tool.',
  };
  const integrationDir = writeIntegration(root, integration);
  mkdirSync(join(integrationDir, 'source'), { recursive: true });
  if (markerFile) {
    writeFileSync(join(integrationDir, 'source', markerFile), 'example\n');
  }
  return integrationDir;
}

test('accepts a PlatformIO build block', () => {
  const root = createRegistry();
  writeBuildIntegration(
    root,
    'pio-firmware',
    { system: 'platformio', environment: 'sticky', projectPath: 'source' },
    'platformio.ini',
  );

  const result = runValidator(root);

  assert.equal(result.status, 0);
});

test('accepts an Arduino build block', () => {
  const root = createRegistry();
  writeBuildIntegration(
    root,
    'arduino-firmware',
    { system: 'arduino', profile: 'sticky', projectPath: 'source' },
    'sketch.yaml',
  );

  const result = runValidator(root);

  assert.equal(result.status, 0);
});

test('rejects an unknown build system', () => {
  const root = createRegistry();
  writeBuildIntegration(
    root,
    'makefile-firmware',
    { system: 'makefile', projectPath: 'source' },
    'Makefile',
  );

  const result = runValidator(root);

  assert.equal(result.status, 1);
  assert.match(result.stderr, /build\.system: must be one of: esp-idf, platformio, arduino/);
});

test('rejects a build block that borrows fields from another build system', () => {
  const root = createRegistry();
  writeBuildIntegration(
    root,
    'pio-with-idf-fields',
    {
      system: 'platformio',
      environment: 'sticky',
      target: 'esp32s3',
      projectPath: 'source',
    },
    'platformio.ini',
  );

  const result = runValidator(root);

  assert.equal(result.status, 1);
  assert.match(result.stderr, /build: contains unsupported field "target"/);
});

test('rejects a PlatformIO project without platformio.ini', () => {
  const root = createRegistry();
  writeBuildIntegration(
    root,
    'pio-without-ini',
    { system: 'platformio', environment: 'sticky', projectPath: 'source' },
    'CMakeLists.txt',
  );

  const result = runValidator(root);

  assert.equal(result.status, 1);
  assert.match(result.stderr, /build\.projectPath: must contain platformio\.ini/);
});

test('rejects an Arduino sketch without a profile name', () => {
  const root = createRegistry();
  writeBuildIntegration(
    root,
    'arduino-without-profile',
    { system: 'arduino', projectPath: 'source' },
    'sketch.yaml',
  );

  const result = runValidator(root);

  assert.equal(result.status, 1);
  assert.match(result.stderr, /build: missing required field "profile"/);
});

test('accepts a valid template integration with local fragments', () => {
  const root = createRegistry();
  const integration = validBase('template-platform', 'template');
  integration.template = {
    outputExtension: 'yaml',
    mimeType: 'text/yaml',
    fileNamePattern: '{integrationId}-{deviceId}',
    headerPath: 'templates/header.yaml',
    options: [
      {
        id: 'display',
        label: 'Sticky display',
        description: 'Adds the required display configuration.',
        path: 'templates/display.yaml',
        required: true,
        defaultSelected: true,
      },
    ],
  };
  const integrationDir = writeIntegration(root, integration);
  mkdirSync(join(integrationDir, 'templates'), { recursive: true });
  writeFileSync(join(integrationDir, 'templates', 'header.yaml'), 'device: reterminal-sticky\n');
  writeFileSync(join(integrationDir, 'templates', 'display.yaml'), 'display: enabled\n');

  const result = runValidator(root);

  assert.equal(result.status, 0);
});

test('accepts a valid download integration', () => {
  const root = createRegistry();
  const integration = validBase('download-platform', 'download');
  integration.download = {
    url: 'https://github.com/example/platform/releases/download/v1.0.0/project.zip',
    version: '1.0.0',
    fileName: 'project.zip',
    sha256: 'a'.repeat(64),
    steps: [
      {
        title: 'Download the project',
        description: 'Download and extract the versioned project archive.',
      },
    ],
  };
  writeIntegration(root, integration);

  const result = runValidator(root);

  assert.equal(result.status, 0);
});

test('accepts a valid flash integration', () => {
  const root = createRegistry();
  const integration = validBase('flash-platform', 'flash');
  integration.flash = {
    versions: [
      {
        version: '1.0.0',
        channel: 'stable',
        manifestUrl: 'https://github.com/example/platform/releases/download/v1.0.0/manifest.json',
        manifestSha256: 'b'.repeat(64),
        releaseUrl: 'https://github.com/example/platform/releases/tag/v1.0.0',
      },
    ],
  };
  writeIntegration(root, integration);

  const result = runValidator(root);

  assert.equal(result.status, 0);
});

test('accepts a community source contribution without committed firmware', () => {
  const root = createRegistry();
  const integration = validBase('community-firmware', 'flash');
  integration.catalogSection = 'community';
  integration.source.path = 'source';
  integration.build = {
    system: 'esp-idf',
    version: 'v5.0.5',
    target: 'esp32s3',
    projectPath: 'source',
  };
  integration.flash = {
    versions: [{
      version: '1.0.0',
      channel: 'stable',
      sourceBuild: true,
    }],
  };
  const integrationDir = writeIntegration(root, integration);
  writeFileSync(join(integrationDir, 'README.md'), '# Community Firmware\n');
  mkdirSync(join(integrationDir, 'source'), { recursive: true });
  writeFileSync(join(integrationDir, 'source', 'CMakeLists.txt'), 'project(example)\n');
  writeFileSync(join(integrationDir, 'source', 'LICENSE'), 'MIT License\n');
  const result = runValidator(root);

  assert.equal(result.status, 0, result.stderr);
});

test('accepts a firmware-only community contribution with verified binaries', () => {
  const root = createRegistry();
  const integration = validBase('firmware-only', 'flash');
  integration.catalogSection = 'community';
  integration.flash = {
    versions: [{
      version: '1.0.0',
      channel: 'stable',
      manifestPath: 'firmware/1.0.0/manifest.json',
    }],
  };
  const integrationDir = writeIntegration(root, integration);
  writeFileSync(join(integrationDir, 'README.md'), '# Firmware-only contribution\n');
  mkdirSync(join(integrationDir, 'firmware', '1.0.0'), { recursive: true });
  const binary = Buffer.from([0xe9, 0x01, 0x02, 0x03]);
  const sha256 = createHash('sha256').update(binary).digest('hex');
  writeFileSync(join(integrationDir, 'firmware', '1.0.0', 'firmware.bin'), binary);
  writeFileSync(
    join(integrationDir, 'firmware', '1.0.0', 'manifest.json'),
    `${JSON.stringify({
      name: 'Firmware-only contribution',
      version: '1.0.0',
      flashSize: '16MB',
      builds: [{
        chipFamily: 'ESP32-S3',
        parts: [{ path: 'firmware.bin', offset: 65536, size: binary.length, sha256 }],
      }],
    }, null, 2)}\n`,
  );

  const result = runValidator(root);

  assert.equal(result.status, 0, result.stderr);
});

function writeFlashPackage(integrationDir, packageDir, version, binary = Buffer.from([0xe9, 0x01, 0x02, 0x03])) {
  mkdirSync(join(integrationDir, packageDir), { recursive: true });
  const sha256 = createHash('sha256').update(binary).digest('hex');
  writeFileSync(join(integrationDir, packageDir, 'firmware.bin'), binary);
  writeFileSync(
    join(integrationDir, packageDir, 'manifest.json'),
    `${JSON.stringify({
      name: 'Variant firmware',
      version,
      builds: [{
        chipFamily: 'ESP32-S3',
        parts: [{ path: 'firmware.bin', offset: 0, size: binary.length, sha256 }],
      }],
    }, null, 2)}\n`,
  );
}

function variantFirmware(id) {
  const integration = validBase(id, 'flash');
  integration.catalogSection = 'community';
  integration.flash = {
    variants: [
      { id: 'default', label: 'Default', description: 'US, UA, DE, FR, and HE layouts' },
      { id: 'chinese', label: 'Chinese' },
    ],
    versions: [
      {
        version: '1.1.0',
        channel: 'stable',
        variants: [
          { id: 'default', manifestPath: 'firmware/1.1.0/default/manifest.json' },
          { id: 'chinese', manifestPath: 'firmware/1.1.0/chinese/manifest.json' },
        ],
      },
      {
        version: '1.0.0',
        channel: 'stable',
        manifestPath: 'firmware/1.0.0/manifest.json',
      },
    ],
  };
  return integration;
}

function writeVariantFirmware(root, integration) {
  const integrationDir = writeIntegration(root, integration);
  writeFileSync(join(integrationDir, 'README.md'), '# Variant firmware\n');
  writeFlashPackage(integrationDir, 'firmware/1.1.0/default', '1.1.0');
  writeFlashPackage(integrationDir, 'firmware/1.1.0/chinese', '1.1.0', Buffer.from([0xe9, 0x04, 0x05]));
  writeFlashPackage(integrationDir, 'firmware/1.0.0', '1.0.0');
  return integrationDir;
}

test('accepts firmware variants beside an earlier single-package version', () => {
  const root = createRegistry();
  writeVariantFirmware(root, variantFirmware('variant-firmware'));

  const result = runValidator(root);

  assert.equal(result.status, 0, result.stderr);
});

test('rejects variant packages that are undeclared, repeated, or mixed with another delivery method', () => {
  const root = createRegistry();
  const integration = variantFirmware('variant-mistakes');
  integration.flash.versions[0].variants.push(
    { id: 'japanese', manifestPath: 'firmware/1.1.0/chinese/manifest.json' },
    { id: 'chinese', manifestPath: 'firmware/1.1.0/chinese/manifest.json' },
  );
  integration.flash.versions[1].variants = [{ id: 'default', manifestPath: 'firmware/1.0.0/manifest.json' }];
  writeVariantFirmware(root, integration);

  const result = runValidator(root);

  assert.equal(result.status, 1);
  assert.match(result.stderr, /versions\[0\]\.variants\[2\]\.id: "japanese" is not declared in flash\.variants/);
  assert.match(result.stderr, /versions\[0\]\.variants\[3\]\.id: duplicates variant "chinese" in this version/);
  assert.match(result.stderr, /versions\[0\]\.variants\[3\]\.manifestPath: is already used by another variant of this version/);
  assert.match(result.stderr, /versions\[1\]: must use exactly one firmware delivery method/);
});

test('rejects a declared variant that no version offers and version variants without declarations', () => {
  const root = createRegistry();
  const unused = variantFirmware('variant-unused');
  unused.flash.variants.push({ id: 'korean', label: 'Korean' });
  writeVariantFirmware(root, unused);
  const undeclared = variantFirmware('variant-undeclared');
  delete undeclared.flash.variants;
  writeVariantFirmware(root, undeclared);

  const result = runValidator(root);

  assert.equal(result.status, 1);
  assert.match(result.stderr, /variant-unused\/firmware\.json\.flash\.variants\[2\]\.id: "korean" is not offered by any firmware version/);
  assert.match(result.stderr, /variant-undeclared\/firmware\.json\.flash\.versions\[0\]\.variants: requires flash\.variants to declare each variant/);
});

test('rejects community variants where the newest release omits the default variant or duplicates the firmware name', () => {
  const root = createRegistry();
  const split = variantFirmware('sticky-os');
  split.name = 'Sticky OS';
  split.flash.variants = [
    { id: 'default', label: 'Standard' },
    { id: 'sticky-os', label: 'Sticky OS' },
  ];
  split.flash.versions = [
    {
      version: '1.12.0',
      channel: 'stable',
      variants: [{ id: 'sticky-os', manifestPath: 'firmware/1.12.0/sticky-os/manifest.json' }],
    },
    {
      version: '1.6.0',
      channel: 'stable',
      manifestPath: 'firmware/1.6.0/manifest.json',
    },
  ];
  const integrationDir = writeIntegration(root, split);
  writeFileSync(join(integrationDir, 'README.md'), '# Sticky OS\n');
  writeFlashPackage(integrationDir, 'firmware/1.12.0/sticky-os', '1.12.0');
  writeFlashPackage(integrationDir, 'firmware/1.6.0', '1.6.0');

  const result = runValidator(root);

  assert.equal(result.status, 1);
  assert.match(result.stderr, /flash\.versions\[0\]: must include the default variant "default"/);
  assert.match(result.stderr, /flash\.variants\[1\]\.id: duplicates the firmware id "sticky-os"/);
  assert.match(result.stderr, /flash\.variants\[1\]\.label: duplicates the firmware name "Sticky OS"/);
});

test('keeps variants to community and partner firmware-only packages', () => {
  const root = createRegistry();
  const official = variantFirmware('variant-official');
  official.group = 'official';
  official.catalogSection = 'official';
  writeVariantFirmware(root, official);
  const source = variantFirmware('variant-source');
  source.source.path = 'source';
  source.build = { system: 'platformio', environment: 'sticky', projectPath: 'source' };
  source.flash.versions.unshift({ version: '1.2.0', channel: 'stable', sourceBuild: true });
  const sourceDir = writeVariantFirmware(root, source);
  mkdirSync(join(sourceDir, 'source'), { recursive: true });
  writeFileSync(join(sourceDir, 'source', 'platformio.ini'), '[env:sticky]\n');
  writeFileSync(join(sourceDir, 'source', 'LICENSE'), 'MIT\n');

  const result = runValidator(root);

  assert.equal(result.status, 1);
  assert.match(result.stderr, /variant-official\/firmware\.json\.flash\.variants: is available for community and partner firmware/);
  assert.match(result.stderr, /variant-source\/firmware\.json\.flash\.variants: is available for firmware-only packages/);
});

test('rejects a firmware-only community contribution without a source license', () => {
  const root = createRegistry();
  const integration = validBase('firmware-only-no-license', 'flash');
  integration.catalogSection = 'community';
  delete integration.source.license;
  integration.flash = {
    versions: [{
      version: '1.0.0',
      channel: 'stable',
      manifestPath: 'firmware/1.0.0/manifest.json',
    }],
  };
  const integrationDir = writeIntegration(root, integration);
  writeFileSync(join(integrationDir, 'README.md'), '# Firmware-only contribution\n');

  const result = runValidator(root);

  assert.equal(result.status, 1);
  assert.match(result.stderr, /source\.license: is required for firmware-only packages/);
});

test('rejects a community contribution with local source but no build config', () => {
  const root = createRegistry();
  const integration = validBase('incomplete-source', 'flash');
  integration.catalogSection = 'community';
  integration.source.path = 'source';
  integration.flash = {
    versions: [{
      version: '1.0.0',
      channel: 'stable',
      sourceBuild: true,
    }],
  };
  const integrationDir = writeIntegration(root, integration);
  writeFileSync(join(integrationDir, 'README.md'), '# Incomplete source contribution\n');
  mkdirSync(join(integrationDir, 'source'), { recursive: true });
  writeFileSync(join(integrationDir, 'source', 'LICENSE'), 'MIT License\n');
  const result = runValidator(root);

  assert.equal(result.status, 1);
  assert.match(result.stderr, /build: is required when source\.path is provided/);
});

test('rejects a download-only community catalog entry', () => {
  const root = createRegistry();
  const integration = validBase('source-link-only', 'download');
  integration.catalogSection = 'community';
  integration.download = {
    url: 'https://github.com/example/platform/releases/download/v1.0.0/project.zip',
    steps: [{ title: 'Download', description: 'Download the source archive.' }],
  };
  writeIntegration(root, integration);

  const result = runValidator(root);

  assert.equal(result.status, 1);
  assert.match(result.stderr, /must be "flash" or "external" for the community catalog section/);
});

function externalCommunity() {
  return {
    ...validBase('external-community', 'external'),
    catalogSection: 'community',
    external: {
      label: 'Visit project website',
      url: 'https://example.com/sticky/setup',
      description: 'Generate and install a device-specific image on the project website.',
      submission: {
        hostingReason: 'The installer generates an image with device-specific configuration.',
        userFlow: 'Select Sticky, configure a dashboard, connect USB, install, and verify the display.',
        siteRequirements: 'No account or payment. USB access is requested by the browser installer; settings stay local.',
      },
    },
  };
}

test('accepts an external community entry with its review submission and no firmware package', () => {
  const root = createRegistry();
  writeIntegration(root, externalCommunity());
  const result = runValidator(root);
  assert.equal(result.status, 0, result.stderr);
});

test('accepts coordinated partner external delivery and rejects missing review or build mixing', () => {
  for (const variant of ['valid', 'submission', 'sourcePath', 'build', 'mode']) {
    const root = createRegistry();
    const integration = externalCommunity();
    integration.group = 'partner';
    integration.catalogSection = 'platform';
    delete integration.author;
    delete integration.category;
    if (variant === 'submission') delete integration.external.submission;
    if (variant === 'sourcePath') integration.source.path = 'source';
    if (variant === 'build') integration.build = { system: 'platformio', environment: 'test', projectPath: 'source' };
    if (variant === 'mode') integration.mode = 'download';
    writeIntegration(root, integration);
    const result = runValidator(root);
    assert.equal(result.status, variant === 'valid' ? 0 : 1, result.stderr);
    if (variant === 'submission') assert.match(result.stderr, /external.submission/);
    if (['sourcePath', 'build'].includes(variant)) assert.match(result.stderr, /external installation workflow/);
    if (variant === 'mode') assert.match(result.stderr, /for partner firmware/);
  }
});

test('requires the external submission, category and author and accepts short usage conditions', () => {
  for (const field of ['hostingReason', 'userFlow', 'siteRequirements']) {
    const root = createRegistry();
    const integration = externalCommunity();
    delete integration.external.submission[field];
    writeIntegration(root, integration);
    const result = runValidator(root);
    assert.equal(result.status, 1);
    assert.ok(result.stderr.includes(field));
  }
  for (const field of ['category', 'author']) {
    const root = createRegistry();
    const integration = externalCommunity();
    delete integration[field];
    writeIntegration(root, integration);
    assert.equal(runValidator(root).status, 1);
  }
  const root = createRegistry();
  const integration = externalCommunity();
  integration.external.submission.siteRequirements = '无需';
  writeIntegration(root, integration);
  assert.equal(runValidator(root).status, 0);
});

test('rejects external entries with a missing submission or conflicting flash metadata', () => {
  for (const conflict of ['submission', 'flash']) {
    const root = createRegistry();
    const integration = externalCommunity();
    if (conflict === 'submission') delete integration.external.submission;
    else integration.flash = { versions: [{ version: '1.0.0' }] };
    writeIntegration(root, integration);
    const result = runValidator(root);
    assert.equal(result.status, 1);
    assert.match(result.stderr, conflict === 'submission' ? /external.submission/ : /cannot include the "flash" object/);
  }
});

test('rejects private destinations, credentials, and empty external delivery reasons', () => {
  for (const url of ['https://127.0.0.1/', 'https://[::1]/', 'https://name:password@example.com/', 'https://intranet.local/']) {
    const root = createRegistry();
    const integration = externalCommunity();
    integration.external.url = url;
    writeIntegration(root, integration);
    assert.match(runValidator(root).stderr, /public website hostname/);
  }
  const root = createRegistry();
  const integration = externalCommunity();
  integration.external.submission.hostingReason = ' '.repeat(40);
  writeIntegration(root, integration);
  assert.match(runValidator(root).stderr, /hostingReason/);
});

test('reports a directory and integration ID mismatch', () => {
  const root = createRegistry();
  const integration = validBase('metadata-id', 'external');
  integration.external = {
    label: 'Open official tool',
    url: 'https://example.com/tool',
    description: 'Continue in the maintained upstream tool.',
  };
  const integrationDir = writeIntegration(root, integration);
  const mismatchedDir = join(root, 'firmwares', 'directory-id');
  renameSync(integrationDir, mismatchedDir);

  const result = runValidator(root);

  assert.equal(result.status, 1);
  assert.match(result.stderr, /must match the directory name "directory-id"/);
});

test('rejects a text file disguised as an SVG asset', () => {
  const root = createRegistry();
  const integration = validBase('unsafe-assets', 'external');
  integration.external = {
    label: 'Open official tool',
    url: 'https://example.com/tool',
    description: 'Continue in the maintained upstream tool.',
  };
  const integrationDir = writeIntegration(root, integration);
  writeFileSync(join(integrationDir, 'assets', 'logo.svg'), 'plain text\n');

  const result = runValidator(root);

  assert.equal(result.status, 1);
  assert.match(result.stderr, /does not contain an SVG root element/);
});

test('rejects an invalid flash manifest hash', () => {
  const root = createRegistry();
  const integration = validBase('invalid-flash', 'flash');
  integration.flash = {
    versions: [
      {
        version: '1.0.0',
        channel: 'stable',
        manifestUrl: 'https://github.com/example/platform/releases/download/v1.0.0/manifest.json',
        manifestSha256: 'not-a-sha256',
        releaseUrl: 'https://github.com/example/platform/releases/tag/v1.0.0',
      },
    ],
  };
  writeIntegration(root, integration);

  const result = runValidator(root);

  assert.equal(result.status, 1);
  assert.match(result.stderr, /manifestSha256: must contain between 64 and 64 characters/);
});

test('rejects a community firmware entry without a category', () => {
  const root = createRegistry();
  const integration = validBase('missing-category', 'flash');
  integration.catalogSection = 'community';
  delete integration.category;
  integration.flash = {
    versions: [{
      version: '1.0.0',
      channel: 'stable',
      sourceBuild: true,
    }],
  };
  const integrationDir = writeIntegration(root, integration);
  writeFileSync(join(integrationDir, 'README.md'), '# Missing Category\n');
  mkdirSync(join(integrationDir, 'source'), { recursive: true });
  writeFileSync(join(integrationDir, 'source', 'CMakeLists.txt'), 'project(example)\n');
  writeFileSync(join(integrationDir, 'source', 'LICENSE'), 'MIT License\n');
  integration.source.path = 'source';
  integration.build = {
    system: 'esp-idf',
    version: 'v5.4',
    target: 'esp32s3',
    projectPath: 'source',
  };
  writeFileSync(
    join(integrationDir, 'firmware.json'),
    `${JSON.stringify(integration, null, 2)}\n`,
  );

  const result = runValidator(root);

  assert.equal(result.status, 1);
  assert.match(result.stderr, /category: is required for community firmware entries/);

  integration.category = 'writing';
  writeFileSync(
    join(integrationDir, 'firmware.json'),
    `${JSON.stringify(integration, null, 2)}\n`,
  );
  const writingResult = runValidator(root);
  assert.equal(writingResult.status, 0, writingResult.stderr);

  integration.category = 'health';
  writeFileSync(
    join(integrationDir, 'firmware.json'),
    `${JSON.stringify(integration, null, 2)}\n`,
  );
  const healthResult = runValidator(root);
  assert.equal(healthResult.status, 0, healthResult.stderr);
});

test('rejects an unsupported firmware category', () => {
  const root = createRegistry();
  const integration = validBase('bad-category', 'external');
  integration.category = 'sports';
  integration.external = {
    label: 'Open official tool',
    url: 'https://example.com/tool',
    description: 'Continue in the maintained upstream tool.',
  };
  writeIntegration(root, integration);

  const result = runValidator(root);

  assert.equal(result.status, 1);
  assert.match(result.stderr, /category: must be one of: ereader, productivity, writing, personal, health, weather, finance, tools, fun, smart-home/);
});

test('accepts a printable design card with a preview photo', () => {
  const root = createRegistry();
  writePrintable(root, validPrintable('desk-stand'));

  const result = runValidator(root);

  assert.equal(result.status, 0, result.stderr);
  assert.match(result.stdout, /Registry validation passed \(0 firmware\(s\), 1 printable\(s\)\)\./);
});

test('accepts a printable design that leaves out the description and the platform name', () => {
  const root = createRegistry();
  const printable = validPrintable('link-only-stand');
  delete printable.description;
  delete printable.download.platform;
  delete printable.download.license;
  writePrintable(root, printable);

  const result = runValidator(root);

  assert.equal(result.status, 0, result.stderr);
  assert.match(result.stdout, /Registry validation passed \(0 firmware\(s\), 1 printable\(s\)\)\./);
});

test('accepts the other category on a printable design and on a firmware entry', () => {
  const printableRoot = createRegistry();
  const printable = validPrintable('other-part');
  printable.category = 'other';
  writePrintable(printableRoot, printable);

  const printableResult = runValidator(printableRoot);
  assert.equal(printableResult.status, 0, printableResult.stderr);

  const firmwareRoot = createRegistry();
  const firmware = validBase('other-app', 'external');
  firmware.category = 'other';
  firmware.external = {
    label: 'Open official tool',
    url: 'https://example.com/tool',
    description: 'Continue in the maintained upstream tool.',
  };
  writeIntegration(firmwareRoot, firmware);

  const firmwareResult = runValidator(firmwareRoot);
  assert.equal(firmwareResult.status, 0, firmwareResult.stderr);
});

test('rejects a printable design with firmware-only fields', () => {
  const root = createRegistry();
  const printable = validPrintable('hosted-case');
  printable.mode = 'external';
  printable.catalogSection = 'printables';
  writePrintable(root, printable);

  const result = runValidator(root);

  assert.equal(result.status, 1);
  assert.match(result.stderr, /printables\/hosted-case\/printable\.json: contains unsupported field "mode"/);
  assert.match(result.stderr, /contains unsupported field "catalogSection"/);
});

test('rejects a printable design without a category', () => {
  const root = createRegistry();
  const printable = validPrintable('no-category-stand');
  delete printable.category;
  writePrintable(root, printable);

  const result = runValidator(root);

  assert.equal(result.status, 1);
  assert.match(result.stderr, /printable\.json: missing required field "category"/);
});

test('rejects a firmware category on a printable design', () => {
  const root = createRegistry();
  const printable = validPrintable('fun-stand');
  printable.category = 'fun';
  writePrintable(root, printable);

  const result = runValidator(root);

  assert.equal(result.status, 1);
  assert.match(result.stderr, /category: must be one of: case, stand, mount, accessory, reference/);
});

test('rejects a printable design whose download page is not HTTPS', () => {
  const root = createRegistry();
  const printable = validPrintable('http-stand');
  printable.download.url = 'http://www.printables.com/model/example';
  writePrintable(root, printable);

  const result = runValidator(root);

  assert.equal(result.status, 1);
  assert.match(result.stderr, /download\.url: must use HTTPS/);
});

function jpegOfSize(bytes) {
  const buffer = Buffer.alloc(bytes, 0);
  buffer[0] = 0xff;
  buffer[1] = 0xd8;
  buffer[2] = 0xff;
  return buffer;
}

function webpOfSize(bytes) {
  const buffer = Buffer.alloc(bytes, 0);
  buffer.write('RIFF', 0, 'ascii');
  buffer.writeUInt32LE(bytes - 8, 4);
  buffer.write('WEBP', 8, 'ascii');
  return buffer;
}

test('accepts preview photos larger than 1 MB and at most 5 MB', () => {
  const printableRoot = createRegistry();
  const printable = validPrintable('large-photo-stand');
  const printableDir = writePrintable(printableRoot, printable);
  writeFileSync(join(printableDir, 'assets', 'preview.jpg'), jpegOfSize((1024 * 1024) + 1));

  const printableResult = runValidator(printableRoot);
  assert.equal(printableResult.status, 0, printableResult.stderr);

  const firmwareRoot = createRegistry();
  const firmware = validBase('large-preview-app', 'external');
  firmware.external = {
    label: 'Open official tool',
    url: 'https://example.com/tool',
    description: 'Continue in the maintained upstream tool.',
  };
  const firmwareDir = writeIntegration(firmwareRoot, firmware);
  writeFileSync(join(firmwareDir, 'assets', 'preview.webp'), webpOfSize((1024 * 1024) + 1));

  const firmwareResult = runValidator(firmwareRoot);
  assert.equal(firmwareResult.status, 0, firmwareResult.stderr);
});

test('rejects preview photos larger than 5 MB', () => {
  const printableRoot = createRegistry();
  const printable = validPrintable('huge-photo-stand');
  const printableDir = writePrintable(printableRoot, printable);
  writeFileSync(join(printableDir, 'assets', 'preview.jpg'), jpegOfSize((5 * 1024 * 1024) + 1));

  const printableResult = runValidator(printableRoot);
  assert.equal(printableResult.status, 1);
  assert.match(printableResult.stderr, /preview\.image: must not exceed 5 MB/);

  const firmwareRoot = createRegistry();
  const firmware = validBase('huge-preview-app', 'external');
  firmware.external = {
    label: 'Open official tool',
    url: 'https://example.com/tool',
    description: 'Continue in the maintained upstream tool.',
  };
  const firmwareDir = writeIntegration(firmwareRoot, firmware);
  writeFileSync(join(firmwareDir, 'assets', 'preview.webp'), webpOfSize((5 * 1024 * 1024) + 1));

  const firmwareResult = runValidator(firmwareRoot);
  assert.equal(firmwareResult.status, 1);
  assert.match(firmwareResult.stderr, /assets\.preview: must not exceed 5 MB/);
});

test('rejects a printable design whose preview photo is missing', () => {
  const root = createRegistry();
  const printable = validPrintable('no-photo-stand');
  printable.preview.image = 'assets/missing.jpg';
  writePrintable(root, printable);

  const result = runValidator(root);

  assert.equal(result.status, 1);
  assert.match(result.stderr, /preview\.image: references a missing file: assets\/missing\.jpg/);
});

test('rejects a printable design whose id does not match its directory', () => {
  const root = createRegistry();
  const printable = validPrintable('desk-stand');
  const printableDir = writePrintable(root, printable);
  printable.id = 'other-stand';
  writeFileSync(join(printableDir, 'printable.json'), `${JSON.stringify(printable, null, 2)}\n`);

  const result = runValidator(root);

  assert.equal(result.status, 1);
  assert.match(result.stderr, /id: must match the directory name "desk-stand"/);
});
