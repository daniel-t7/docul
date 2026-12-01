const path = require('path');
const { getDefaultConfig } = require('expo/metro-config');

const projectRoot = __dirname;
// The local `docul` package lives at the repository root.
const workspaceRoot = path.resolve(projectRoot, '..');

const config = getDefaultConfig(projectRoot);

// Metro only watches the app directory by default, so files from the local
// `docul` package (outside `example/`) would be ignored.
config.watchFolders = [workspaceRoot];

// Resolve dependencies from the app first, then from the workspace root.
config.resolver.nodeModulesPaths = [
  path.resolve(projectRoot, 'node_modules'),
  path.resolve(workspaceRoot, 'node_modules'),
];

// `docul` is the workspace root itself rather than a package inside
// `node_modules`, so map it explicitly. This also makes `npm install` in the
// example optional for Metro resolution.
//
// Expo SDK 58's HMR client expects pretty-format v29, which exposes a CommonJS
// `default` export. A hoisted pretty-format v30 at the workspace root resolves
// through its ESM shim (`build/index.mjs`) and crashes at startup with
// "Cannot read property 'default' of undefined". Pin the copy Expo itself
// depends on, whether or not `example/node_modules` is installed.
const expoDir = path.dirname(require.resolve('expo/package.json'));
const expoPrettyFormat = path.dirname(
  require.resolve('pretty-format/package.json', { paths: [expoDir] }),
);

config.resolver.extraNodeModules = {
  'docul-sdk': workspaceRoot,
  'pretty-format': expoPrettyFormat,
};

// `extraNodeModules` is only a fallback, so it does not override the hoisted
// v30 copy in the workspace root. Force every `pretty-format` import to the
// Expo-compatible v29 build.
const resolveRequest = config.resolver.resolveRequest;
config.resolver.resolveRequest = (context, moduleName, platform) => {
  if (moduleName === 'pretty-format') {
    return {
      type: 'sourceFile',
      filePath: require.resolve('pretty-format', { paths: [expoDir] }),
    };
  }
  return resolveRequest
    ? resolveRequest(context, moduleName, platform)
    : context.resolveRequest(context, moduleName, platform);
};

// Keep a single copy of react/react-native when the example has its own
// `node_modules`: do not walk up from packages inside `node_modules`.
config.resolver.disableHierarchicalLookup = true;

module.exports = config;
