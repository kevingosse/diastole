<!-- Sends more than anybody can read, once it's on screen for sure. -->
<script lang="ts">
  import { app } from "host";
  setTimeout(() => { for (;;) app.setVolume(0.5); }, 1000);
</script>

<h1>Flood</h1>
