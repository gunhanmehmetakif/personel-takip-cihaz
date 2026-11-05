import { createApp } from './app.js';

const port = Number(process.env.PORT ?? 8080);
const app = createApp();
await app.listen(port, '0.0.0.0');
console.log(`Mock sunucu hazır: http://localhost:${port}/yonetim (cihaz için PC IP:${port})`);

const shutdown = async () => { await app.stop(); process.exit(0); };
process.on('SIGINT', shutdown);
process.on('SIGTERM', shutdown);
