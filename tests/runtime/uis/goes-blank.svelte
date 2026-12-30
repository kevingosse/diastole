<!-- Loses its whole content when somebody clicks the button. -->
<script lang="ts">
  let gone = $state(false);
</script>

{#if !gone}<button onclick={() => (gone = true)}>Go blank</button>{/if}

<style>
  button { width: 200px; height: 100px; background: #205080; color: white; }
</style>
