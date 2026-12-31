<script>
  let { App, onfail } = $props();
</script>

<!-- An error while drawing removes the UI. The runtime then brings the previous one back. -->
<svelte:boundary onerror={onfail}>
  <App />
  {#snippet failed()}{/snippet}
</svelte:boundary>
