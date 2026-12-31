<script lang="ts">
  import { app } from "host";
</script>

<main>
  <h1>{app.title}</h1>
  {#each app.tasks as task (task.id)}
    <p>{task.title} ({task.columnId}) <button onclick={() => app.deleteTask(task.id)}>Delete</button></p>
  {/each}
</main>

<style>
  main { height: 100%; overflow: auto; padding: 16px; background: white; color: black; }
  h1 { font-size: 20px; }
</style>
