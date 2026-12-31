<script lang="ts">
  let clicks = $state(0), doubles = $state(0);
</script>

<header><b>Title</b><button onclick={() => clicks++} ondblclick={() => doubles++}>{clicks}</button></header>
<p>Text</p>

<style>
  header { app-region: drag; display: flex; justify-content: space-between; height: 60px; padding: 10px; background: #334; color: white; }
  button { app-region: no-drag; width: 80px; }
</style>
