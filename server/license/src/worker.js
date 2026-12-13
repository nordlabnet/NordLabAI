// Cloudflare Worker entry: D1 database bound as DB (see wrangler.toml.example).
import { createApp } from './app.js';
import { D1Store } from './store.js';

export default {
  async fetch(request, env) {
    return createApp({ store: new D1Store(env.DB), env })(request);
  },
};
