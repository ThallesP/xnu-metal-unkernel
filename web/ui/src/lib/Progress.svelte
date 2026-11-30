<script>
  // Where a boot is: the steps, a bar (measured while the kernel downloads, moving otherwise), the time so far
  // and what the disk has read. Never still while something is happening.
  let { phase, steps, progress, elapsed, disk, status, failed, failedAt } = $props();
  const order = $derived(steps.map((s) => s.id));
  const at = $derived(phase === 'done' ? steps.length : order.indexOf(failed ? failedAt : phase));
  const measured = $derived(phase === 'kernel' && progress?.total > 0 ? Math.min(1, progress.done / progress.total) : null);
  const finished = $derived(phase === 'ready' || phase === 'done');
  const fmtMB = (b) => (b >= 1e9 ? `${(b / 1e9).toFixed(2)} GB` : `${(b / 1e6).toFixed(b < 1e7 ? 1 : 0)} MB`);
  const fmtTime = (ms) => (ms < 60e3 ? `${(ms / 1000).toFixed(1)} s` : `${Math.floor(ms / 60e3)} min ${Math.floor((ms % 60e3) / 1000)} s`);
</script>

<section class="progress" aria-label="Boot progress">
  <ol class="steps">
    {#each steps as s, i (s.id)}
      {@const state = failed && i === Math.max(at, 0) ? 'failed' : i < at || (finished && i === at) ? 'done' : i === at ? 'current' : 'todo'}
      <li class={state} aria-current={state === 'current' ? 'step' : undefined}>
        <span class="dot" aria-hidden="true">
          {#if state === 'done'}
            <svg viewBox="0 0 16 16" fill="none" stroke="currentColor" stroke-width="2" stroke-linecap="round" stroke-linejoin="round"><path d="M4 8.5l2.5 2.5 5.5-6"/></svg>
          {:else if state === 'failed'}
            <svg viewBox="0 0 16 16" fill="none" stroke="currentColor" stroke-width="2" stroke-linecap="round"><path d="M5 5l6 6M11 5l-6 6"/></svg>
          {/if}
        </span>
        <span class="name">{s.label}</span>
      </li>
    {/each}
  </ol>

  <div class="bar" class:indeterminate={measured === null && !finished && !failed} class:full={finished} class:failed
    role="progressbar" aria-label="Boot progress" aria-valuemin="0" aria-valuemax="100"
    aria-valuenow={measured !== null ? Math.round(measured * 100) : finished ? 100 : undefined}>
    <span style:width={measured !== null ? `${measured * 100}%` : finished ? '100%' : failed ? '100%' : undefined}></span>
  </div>

  <div class="meta">
    <p id="status" class="status" class:failed aria-live="polite">{status}</p>
    <p class="numbers">
      {#if disk && disk.reads > 0}<span>{disk.reads.toLocaleString()} disk reads{#if disk.fetchedBytes > 0}, {fmtMB(disk.fetchedBytes)} read{/if}</span>{/if}
      <span class="time">{fmtTime(elapsed)}</span>
    </p>
  </div>
</section>

<style>
  .progress { display: grid; gap: 0.75rem; }
  .steps { list-style: none; margin: 0; padding: 0; display: flex; flex-wrap: wrap; gap: 0.5rem 1.25rem; }
  .steps li { display: flex; align-items: center; gap: 0.5rem; font-size: 13px; color: var(--text-3); }
  .dot {
    width: 1.125rem; height: 1.125rem; border-radius: 50%; flex: none; display: grid; place-items: center;
    border: 1.5px solid var(--border-strong); color: var(--accent-text);
  }
  .dot svg { width: 0.75rem; height: 0.75rem; }
  li.done { color: var(--text-2); }
  li.done .dot { background: var(--accent); border-color: var(--accent); }
  li.current { color: var(--text-1); font-weight: 500; }
  li.current .dot { border-color: var(--accent); box-shadow: inset 0 0 0 3px var(--app-bg), inset 0 0 0 9px var(--accent); animation: pulse 1.4s ease-in-out infinite; }
  li.failed { color: var(--danger); font-weight: 500; }
  li.failed .dot { background: var(--danger); border-color: var(--danger); color: oklch(0.99 0 0); }
  @keyframes pulse { 50% { box-shadow: inset 0 0 0 3px var(--app-bg), inset 0 0 0 9px color-mix(in oklch, var(--accent) 55%, transparent); } }

  .bar { position: relative; height: 0.375rem; border-radius: 99px; background: var(--surface-2); overflow: hidden; }
  .bar span { position: absolute; inset: 0 auto 0 0; width: 0; border-radius: inherit; background: var(--accent); transition: width 200ms ease; }
  .bar.full span { background: var(--ok); }
  .bar.failed span { background: var(--danger); }
  .bar.indeterminate span { width: 35%; animation: slide 1.3s cubic-bezier(0.45, 0, 0.55, 1) infinite; }
  @keyframes slide { from { transform: translateX(-100%); } to { transform: translateX(290%); } }

  .meta { display: flex; flex-wrap: wrap; align-items: baseline; justify-content: space-between; gap: 0.25rem 1rem; }
  .status { color: var(--text-2); font-size: 14px; overflow-wrap: anywhere; min-height: 1.55em; }
  .status.failed { color: var(--danger); }
  .numbers { display: flex; gap: 1rem; font-size: 13px; color: var(--text-3); font-variant-numeric: tabular-nums; }
  .time { color: var(--text-2); }
</style>
