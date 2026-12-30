<script lang="ts">
  import { app } from "host";
</script>

<main>
  <h1>{app.family}</h1>
  {#each app.devices as device (device.id)}
    <p>{device.roomId}: {device.name} ({device.kind})</p>
  {/each}
</main>

<style>
  main { height: 100%; overflow: auto; padding: 16px; background: white; color: black; }
  h1 { font-size: 20px; }
</style>
