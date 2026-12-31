<script lang="ts">
  import { app } from "host";
</script>

<main>
  <h1>Processes</h1>
  {#each app.processes as p (p.pid)}
    <p>{p.name} {Math.round(p.cpu * 100)} % {p.memoryMb} MB <button onclick={() => app.endProcess(p.pid)}>End</button></p>
  {/each}
</main>

<style>
  main { height: 100%; overflow: auto; padding: 16px; background: white; color: black; }
  h1 { font-size: 20px; }
</style>
