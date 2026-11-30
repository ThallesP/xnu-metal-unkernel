<script>
  // A choice of a few options in one track; the selected one sits on a thumb that slides to it
  let { options, value = $bindable(), label, disabled = false } = $props();
  const index = $derived(Math.max(0, options.findIndex((o) => o.value === value)));
  function key(e) {
    if (e.key !== 'ArrowRight' && e.key !== 'ArrowLeft') return;
    e.preventDefault();
    const i = (index + (e.key === 'ArrowRight' ? 1 : options.length - 1)) % options.length;
    value = options[i].value;
    e.currentTarget.querySelectorAll('button')[i]?.focus();
  }
</script>

<div class="track" role="radiogroup" aria-label={label} style:--n={options.length} style:--i={index} onkeydown={key} tabindex="-1">
  <span class="thumb" aria-hidden="true"></span>
  {#each options as o (o.value)}
    <button type="button" role="radio" aria-checked={o.value === value} tabindex={o.value === value ? 0 : -1} {disabled}
      class:on={o.value === value} onclick={() => (value = o.value)}>
      <span class="name">{o.label}</span>
      {#if o.hint}<span class="hint">{o.hint}</span>{/if}
    </button>
  {/each}
</div>

<style>
  .track {
    position: relative; display: grid; grid-template-columns: repeat(var(--n), 1fr);
    padding: 2px; border-radius: calc(var(--radius-m) + 2px); background: var(--surface-2); border: 1px solid var(--border);
    min-height: var(--control-h);
  }
  .thumb {
    position: absolute; top: 2px; bottom: 2px; left: 2px;
    width: calc((100% - 4px) / var(--n));
    transform: translateX(calc(100% * var(--i)));
    border-radius: var(--radius-m); background: var(--thumb);
    box-shadow: 0 1px 2px oklch(0 0 0 / 0.12), 0 0 0 1px var(--border);
    transition: transform 180ms cubic-bezier(0.2, 0.8, 0.2, 1);
  }
  button {
    position: relative; z-index: 1; display: flex; flex-direction: column; align-items: center; justify-content: center; gap: 0;
    min-height: calc(var(--control-h) - 6px); padding: 0.25rem 0.75rem; border: 0; background: none; border-radius: var(--radius-m);
    font: inherit; font-size: 14px; font-weight: 500; color: var(--text-2); cursor: pointer;
  }
  button.on { color: var(--text-1); }
  button:disabled { cursor: not-allowed; opacity: 0.55; }
  .hint { font-size: 12px; font-weight: 400; color: var(--text-3); }
</style>
