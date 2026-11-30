<script>
  // A command to copy: one line, a square copy button that shows a check for a moment (nothing moves)
  let { code, label = 'Terminal' } = $props();
  let copied = $state(false);
  let timer;
  async function copy() {
    try { await navigator.clipboard.writeText(code); }
    catch {   // no clipboard permission (an insecure origin, an old browser): select the text instead
      const r = document.createRange(); r.selectNodeContents(pre); const s = getSelection(); s.removeAllRanges(); s.addRange(r);
      return;
    }
    copied = true; clearTimeout(timer); timer = setTimeout(() => (copied = false), 1600);
  }
  let pre;
</script>

<div class="code">
  <div class="head">
    <span class="label">{label}</span>
    <button class="btn btn-ghost btn-s btn-icon" type="button" onclick={copy} aria-label={copied ? 'Copied' : 'Copy command'} title={copied ? 'Copied' : 'Copy'}>
      {#if copied}
        <svg viewBox="0 0 16 16" fill="none" stroke="currentColor" stroke-width="1.8" stroke-linecap="round" stroke-linejoin="round" aria-hidden="true"><path d="M3.5 8.5l3 3 6-7"/></svg>
      {:else}
        <svg viewBox="0 0 16 16" fill="none" stroke="currentColor" stroke-width="1.5" stroke-linejoin="round" aria-hidden="true"><rect x="5.5" y="5.5" width="8" height="8" rx="1.5"/><path d="M10.5 5.5v-2a1 1 0 0 0-1-1h-6a1 1 0 0 0-1 1v6a1 1 0 0 0 1 1h2"/></svg>
      {/if}
    </button>
  </div>
  <pre bind:this={pre}><code>{code}</code></pre>
  <span class="sr-only" aria-live="polite">{copied ? 'Copied to the clipboard' : ''}</span>
</div>

<style>
  .code { border: 1px solid var(--border); border-radius: var(--radius-m); background: var(--surface); overflow: hidden; }
  .head { display: flex; align-items: center; justify-content: space-between; padding: 0.25rem 0.25rem 0 0.875rem; }
  .label { font-size: 12px; color: var(--text-3); }
  pre { margin: 0; padding: 0.25rem 0.875rem 0.75rem; overflow-x: auto; font-size: 13px; line-height: 1.5; color: var(--text-1); }
  code { white-space: pre-wrap; overflow-wrap: anywhere; }
</style>
