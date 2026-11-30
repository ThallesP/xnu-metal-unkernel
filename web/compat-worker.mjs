// A throwaway Worker for web/compat.mjs probeWorker(), so nothing it allocates
// stays in the kernel's Worker. ?memory=1 (the page's ?probe=memory) adds the
// memory-growth probe, which reserves up to 8 GiB of address space.
import { probeWorker } from './compat.mjs';
probeWorker({ memory: new URLSearchParams(self.location.search).get('memory') === '1' }).then((r) => self.postMessage(r), (e) => self.postMessage({ error: String(e) }));
