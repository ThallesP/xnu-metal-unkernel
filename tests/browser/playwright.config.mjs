// Browser tests: the same boot cases as tests/guests/run.py, in a real
// browser (headless Chrome), through the page a user sees (web/).
//   cd tests/browser && npm install && npx playwright install chromium && npx playwright test
// XNU_BUILD: boot-iter.sh's output dir (default ../../work/bi).
import { defineConfig, devices } from '@playwright/test';
const port = Number(process.env.PORT || 8089);
export default defineConfig({
  testDir: '.',
  timeout: 180_000,
  workers: Number(process.env.JOBS || 2),
  reporter: [['list']],
  use: { baseURL: `http://localhost:${port}/` },
  webServer: {
    command: `node ../../web/serve.mjs --port ${port}`,
    url: `http://localhost:${port}/`,
    reuseExistingServer: true,
  },
  projects: [
    { name: 'chromium', use: { ...devices['Desktop Chrome'] } },
  ],
});
