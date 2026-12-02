import { defineConfig } from '@vscode/test-cli';

export default defineConfig({
	files: 'out/test/**/*.test.js',
	workspaceFolder: process.env.CODESCOPE_TEST_WORKSPACE,
	env: process.env.CODESCOPE_TEST_WORKSPACE
		? { CODESCOPE_TEST_WORKSPACE: process.env.CODESCOPE_TEST_WORKSPACE }
		: {},
	launchArgs: process.env.CODESCOPE_TEST_PROFILE
		? ['--disable-extensions', '--user-data-dir', process.env.CODESCOPE_TEST_PROFILE]
		: [],
});
