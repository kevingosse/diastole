<!-- Sends more than anybody can read. -->
<script lang="ts">
  import { app } from "host";
  setTimeout(() => { for (;;) app.setVolume(0.5); }, 100);
</script>

<h1>Flood</h1>
