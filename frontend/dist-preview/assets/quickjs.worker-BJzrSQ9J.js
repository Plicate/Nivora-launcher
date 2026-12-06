async function K(e){let t=_(await e),[r,n,{QuickJSWASMModule:i}]=await Promise.all([t.importModuleLoader().then(_),t.importFFI(),import("./module-AYHITEMS-Dcawt555.js").then(_)]),s=await r();s.type="sync";let a=new n(s);return new i(s,a)}function _(e){return e&&"default"in e&&e.default?e.default&&"default"in e.default&&e.default.default?e.default.default:e.default:e}var G={type:"sync",importFFI:()=>import("./ffi-1-Hi3gkx.js").then(e=>e.QuickJSFFI),importModuleLoader:()=>import("./emscripten-module.browser-8gCA4Nxp.js").then(e=>e.default)},ee=G;async function te(e=ee){return K(e)}var S;async function re(){return S??(S=te().then(e=>e)),await S}const ne=16*1024*1024,ie=512*1024,se=4*1024*1024,w=4*1024*1024,oe=256*1024,ae=8*1024,le=1e3,ue=4096,ce=64,de=32,U=self;let l,o,E=!1,m=!1,V=!1,fe=0,q="",y=new Map,x=new Map,N=Promise.resolve(),W=0,A=0,d=!1,z=!1,h,B="",D="";const f=e=>new TextEncoder().encode(e).byteLength,H=e=>typeof e=="object"&&e!==null&&!Array.isArray(e);function X(e){const t=e;return{name:typeof(t==null?void 0:t.name)=="string"?t.name.slice(0,128):"Error",message:typeof(t==null?void 0:t.message)=="string"?t.message:typeof e=="string"?e:"Plugin runtime failed"}}function I(e){const t=X(e);let r=t.message,n=JSON.stringify({name:t.name,message:r})||'{"name":"Error","message":"Plugin runtime failed"}';for(;f(n)>ae&&r.length>0;)r=r.slice(0,Math.floor(r.length/2)),n=JSON.stringify({name:t.name,message:r})||'{"name":"Error","message":"Plugin runtime failed"}';return n}function b(e){try{U.postMessage(e)}catch{}}function g(e,t){let r;try{r=e.dump(t)}catch{r=void 0}finally{t.dispose()}const n=H(r)?{name:typeof r.name=="string"?r.name:"Error",message:typeof r.message=="string"?r.message:"Plugin code threw an error"}:{name:"Error",message:typeof r=="string"?r:"Plugin code threw an error"},i=new Error(n.message);return i.name=n.name,i}function T(e){const t=X(e);return t.name==="InternalError"&&t.message==="interrupted"}function p(e){V||(V=!0,b({type:"fatal",errorJson:I(e)}),C())}function C(){if(!m){m=!0,E=!1,h!==void 0&&clearTimeout(h),h=void 0;for(const e of y.values())try{e.dispose()}catch{}y.clear();for(const e of x.values())try{e.dispose()}catch{}x.clear();try{o==null||o.dispose()}catch{}o=void 0;try{l==null||l.dispose()}catch{}l=void 0}}function v(e=le){W=Date.now()+e,A=0,d=!1}function R(){(!l||!l.hasPendingJob())&&v()}function $(e){if(T(e)||d){p(e);return}b({type:"error",errorJson:I(e)})}function M(){const e=l;if(!(!e||!o||m||z)){if(!e.hasPendingJob()){v();return}z=!0;try{const t=e.executePendingJobs(ce);if(t.error){const r=g(t.error.context,t.error);$(r)}}catch(t){$(t instanceof Error?t:new Error(String(t)))}finally{z=!1}if(!(m||l!==e)){if(!e.hasPendingJob()){v();return}h===void 0&&(h=setTimeout(()=>{h=void 0,M()},0))}}}function pe(e,t,r){const n=JSON.stringify({ok:!1,error:JSON.parse(I(r))})||'{"ok":false}',i=e.newString(n);try{t.resolve(i)}finally{i.dispose()}}function he(e){const t=e.newFunction("__hostCall",(r,n)=>{const i=`host-${++fe}`,s=e.newPromise();try{const a=e.getString(r),u=e.getString(n);if(a.length>128||!/^[a-z][a-z0-9]*(?:\.[a-z][a-z0-9]*)+$/i.test(a))throw new Error("Host-call operation must be namespaced");if(f(u)>w)throw new Error("Host-call arguments exceed the size limit");const Z=JSON.parse(u);if(!H(Z))throw new Error("Host-call arguments must be a JSON object");if(y.size>=de)throw new Error("Too many pending plugin host calls");y.set(i,s),b({type:"host-call",id:i,requestId:q,operation:a,argsJson:u})}catch(a){pe(e,s,a)}return s.handle});try{e.defineProp(e.global,"__hostCall",{value:t,configurable:!1,enumerable:!1})}finally{t.dispose()}}function me(e){v();const t=e.evalCode("Object.defineProperty(globalThis, '__hostCall', { writable: false })","<plugin-bridge>");if(t.error)throw g(e,t.error);t.value.dispose()}function k(e){const t=typeof crypto<"u"&&typeof crypto.randomUUID=="function"?crypto.randomUUID().replace(/-/g,""):`${Date.now().toString(36)}${Math.random().toString(36).slice(2)}`;return`__${e}_${t}`}function c(e){const t=JSON.stringify(e);if(typeof t!="string")throw new Error("Could not encode plugin runtime data");return t.replace(/\u2028/g,"\\u2028").replace(/\u2029/g,"\\u2029")}function L(e,t,r){for(let n=t+1;n<e.length;n+=1)if(e[n]==="\\")n+=1;else if(e[n]===r)return n+1;return e.length}function P(e,t){if(e.startsWith("//",t)){const n=e.indexOf(`
`,t+2);return n<0?e.length:n+1}const r=e.indexOf("*/",t+2);return r<0?e.length:r+2}function F(e){return!e||["(","[","{","=",",",":",";","!","?","&","|","return","throw","case","=>"].includes(e)}function Q(e,t){let r=!1;for(let n=t+1;n<e.length;n+=1){const i=e[n];if(i==="\\")n+=1;else if(i==="[")r=!0;else if(i==="]")r=!1;else if(i==="/"&&!r){for(n+=1;/[a-z]/i.test(e[n]||"");)n+=1;return n}else if(i===`
`)return n}return e.length}function ye(e,t){let r=1,n="";for(let i=t;i<e.length;){const s=e[i];if(/\s/.test(s)){i+=1;continue}if(e.startsWith("//",i)||e.startsWith("/*",i)){i=P(e,i);continue}if(s==='"'||s==="'"){i=L(e,i,s),n="literal";continue}if(s==="`"){i=Y(e,i),n="literal";continue}if(s==="/"&&F(n)){i=Q(e,i),n="literal";continue}if(/[A-Za-z_$]/.test(s)){const a=i++;for(;/[\w$]/.test(e[i]||"");)i+=1;n=e.slice(a,i);continue}if(s==="{"&&(r+=1),s==="}"&&--r===0)return i+1;e.startsWith("=>",i)?(n="=>",i+=2):(n=s,i+=1)}return e.length}function Y(e,t){for(let r=t+1;r<e.length;)if(e[r]==="\\")r+=2;else{if(e[r]==="`")return r+1;e.startsWith("${",r)?r=ye(e,r+2):r+=1}return e.length}function ge(e,t){let r=t;for(;r<e.length;)if(/\s/.test(e[r]))r+=1;else if(e.startsWith("//",r)||e.startsWith("/*",r))r=P(e,r);else break;if(!/[A-Za-z_$]/.test(e[r]||""))return;const n=r++;for(;/[\w$]/.test(e[r]||"");)r+=1;return{value:e.slice(n,r),end:r}}function we(e,t){let r="";for(let n=0;n<e.length;){const i=e[n];if(/\s/.test(i)){n+=1;continue}if(e.startsWith("//",n)||e.startsWith("/*",n)){n=P(e,n);continue}if(i==='"'||i==="'"){n=L(e,n,i),r="literal";continue}if(i==="`"){n=Y(e,n),r="literal";continue}if(i==="/"&&F(r)){n=Q(e,n),r="literal";continue}if(/[A-Za-z_$]/.test(i)){const s=n++;for(;/[\w$]/.test(e[n]||"");)n+=1;const a=e.slice(s,n);if(a==="export"){const u=ge(e,n);if((u==null?void 0:u.value)==="default")return`${e.slice(0,s)}globalThis[${c(t)}] =${e.slice(u.end)}`}r=a;continue}e.startsWith("=>",n)?(r="=>",n+=2):(r=i,n+=1)}throw new Error("Plugin entrypoint must have a default export")}function ve(e,t){const r=c(e);return`(() => {
    const MAX_RPC_CHARS = ${w};
    const MAX_VIEW_CHARS = ${oe};
    const manifest = JSON.parse(${r});
    const freezeDeep = (value) => {
      if (value && typeof value === 'object' && !Object.isFrozen(value)) {
        Object.keys(value).forEach((key) => freezeDeep(value[key]));
        Object.freeze(value);
      }
      return value;
    };
    const cloneJson = (value, maxChars = MAX_RPC_CHARS) => {
      const text = JSON.stringify(value);
      if (typeof text !== 'string' || text.length > maxChars) throw new RangeError('Plugin payload exceeds the size limit');
      return JSON.parse(text);
    };
    const parseThemeColor = (value) => {
      if (typeof value !== 'string' || value.length > 16) return '';
      const input = value.trim();
      if (/^#[\\da-f]{3}$/i.test(input)) return ('#' + input.slice(1).split('').map((part) => part + part).join('')).toLowerCase();
      return /^#[\\da-f]{6}$/i.test(input) ? input.toLowerCase() : '';
    };
    const normalizeThemeColor = (value, fallback) => parseThemeColor(value) || parseThemeColor(fallback) || '#000000';
    const requireThemeKey = (name) => {
      if (typeof name !== 'string' || name.length > 256 || !/^[a-z][a-z0-9_.-]{0,255}$/i.test(name) || ['__proto__', 'constructor', 'prototype'].includes(name.toLowerCase())) {
        throw new TypeError('Theme key must be a safe name of at most 256 characters');
      }
      return name;
    };
    const request = (operation, args = {}) => {
      const text = JSON.stringify(args);
      if (typeof text !== 'string' || text.length > MAX_RPC_CHARS) return Promise.reject(new RangeError('Host-call payload exceeds the size limit'));
      return __hostCall(operation, text).then((replyText) => {
        const reply = JSON.parse(replyText);
        if (!reply || reply.ok !== true) {
          const message = reply && reply.error && typeof reply.error.message === 'string' ? reply.error.message : 'Host request failed';
          throw new Error(message);
        }
        return reply.hasValue === false ? undefined : reply.value;
      });
    };
    const subscriptions = new Set();
    const eventHandlers = new Map();
    const actionHandlers = new Map();
    const commandHandlers = new Map();
    const shortcutHandlers = new Map();
    const views = new Map();
    let nextRegistrationId = 0;
    let disposer;
    const subscribe = (registerOperation, unregisterOperation, registerArgs, unregisterArgs, cleanup) => {
      let active = true;
      const registered = request(registerOperation, registerArgs);
      registered.catch(() => undefined);
      const unsubscribe = () => {
        if (!active) return Promise.resolve();
        active = false;
        subscriptions.delete(unsubscribe);
        if (cleanup) cleanup();
        return registered.catch(() => undefined)
          .then(() => request(unregisterOperation, unregisterArgs))
          .then(() => undefined)
          .catch(() => undefined);
      };
      subscriptions.add(unsubscribe);
      return unsubscribe;
    };
    const requireHandler = (definition, handler) => {
      if (!definition || typeof definition.id !== 'string' || !definition.id || typeof handler !== 'function') throw new TypeError('A registration needs an id and a handler');
    };
    const registerHandler = (map, registerOperation, unregisterOperation, definition, handler) => {
      requireHandler(definition, handler);
      if (map.has(definition.id)) throw new Error('A handler is already registered for ' + definition.id);
      map.set(definition.id, handler);
      return subscribe(registerOperation, unregisterOperation, { definition }, { id: definition.id }, () => {
        if (map.get(definition.id) === handler) map.delete(definition.id);
      });
    };
    const registerEvent = (operation, event, listener) => {
      if (typeof event !== 'string' || typeof listener !== 'function') throw new TypeError('An event name and listener are required');
      const listenerId = 'listener-' + (++nextRegistrationId);
      let listeners = eventHandlers.get(event);
      if (!listeners) eventHandlers.set(event, (listeners = new Map()));
      listeners.set(listenerId, listener);
      return subscribe(operation, operation === 'events.on' ? 'events.off' : 'launcher.off', { event, listener_id: listenerId }, { event, listener_id: listenerId }, () => {
        listeners.delete(listenerId);
        if (!listeners.size) eventHandlers.delete(event);
      });
    };
    const fragments = new Map();
    const rawViews = new Map();
    const boundData = new Map();
    const dataBindings = new Map();
    const cancelViewBindings = (viewId) => { for (const binding of Array.from(dataBindings.values())) if (binding.viewId === viewId) void binding.remove(); };
    const expand = (node, depth = 0, budget = { nodes: 0 }, trail = []) => {
      if (!node || typeof node !== 'object' || depth > 10 || ++budget.nodes > 512) throw new Error('UI complexity limit exceeded');
      if (node.type === 'include') {
        if (!fragments.has(node.fragment) || trail.includes(node.fragment)) throw new Error('Missing or cyclic UI fragment');
        return expand(fragments.get(node.fragment), depth + 1, budget, trail.concat(node.fragment));
      }
      const copy = cloneJson(node, MAX_VIEW_CHARS);
      for (const key of ['children', 'fields']) if (Array.isArray(copy[key])) copy[key] = copy[key].map((item) => expand(item, depth + 1, budget, trail));
      for (const key of ['tabs', 'sections']) if (Array.isArray(copy[key])) copy[key] = copy[key].map((item) => ({ ...item, content: expand(item.content, depth + 1, budget, trail) }));
      return copy;
    };
    const materialize = (view) => {
      const copy = { ...cloneJson(view, MAX_VIEW_CHARS), root: expand(view.root) };
      const visit = (node) => {
        const data = boundData.get(JSON.stringify([view.id, node.id]));
        if (data) node[data.field] = cloneJson(data.value, MAX_VIEW_CHARS);
        for (const key of ['children','fields']) for (const child of node[key] || []) visit(child);
        for (const key of ['tabs','sections']) for (const entry of node[key] || []) visit(entry.content);
      };
      visit(copy.root); return copy;
    };
    const refreshFragments = async () => {
      for (const [id, view] of rawViews) { const copy = materialize(view); await request('ui.updateView', { view: copy }); views.set(id, copy); }
    };
    const localize = manifest.i18n || {};
    const locale = typeof localize.default_locale === 'string' ? localize.default_locale : 'en';
    const messages = localize.messages || {};
    const metadata = freezeDeep({
      id: manifest.id,
      name: manifest.name,
      version: manifest.version,
      author: manifest.author || '',
      description: manifest.description || '',
      api_version: manifest.api_version,
      apiVersion: manifest.api_version,
    });
    freezeDeep(manifest);
    const getThemeSnapshot = () => request('theme.get').then((value) => freezeDeep(cloneJson(value, MAX_RPC_CHARS)));
    const api = Object.freeze({
      metadata,
      manifest,
      runtime: Object.freeze({
        getInfo() { return request('runtime.getInfo'); },
        getCapabilities() { return request('runtime.getCapabilities'); },
        getQuotaUsage() { return request('runtime.getQuotaUsage'); },
        assertCapability(name) { return request('runtime.assertCapability', { name }); },
      }),
      permissions: Object.freeze({
        get() { return request('permissions.get'); },
        set(permissions) { return request('permissions.set', { permissions }); },
      }),
      ui: Object.freeze({
        registerFragment(id, node) {
          if (typeof id !== 'string' || !/^[a-zA-Z0-9._-]{1,96}$/.test(id) || fragments.size >= 128 || fragments.has(id)) throw new Error('Invalid, duplicate or excessive fragment');
          fragments.set(id, cloneJson(node, MAX_VIEW_CHARS));
          return subscribe('ui.fragment', 'ui.fragment', { id }, { id }, () => fragments.delete(id));
        },
        async updateFragment(id, node) {
          if (!fragments.has(id)) throw new Error('Unknown fragment');
          await request('ui.fragment', { id });
          const before = fragments.get(id);
          fragments.set(id, cloneJson(node, MAX_VIEW_CHARS));
          try { for (const view of rawViews.values()) materialize(view); await refreshFragments(); }
          catch (error) { fragments.set(id, before); throw error; }
        },
        bindData(viewId, nodeId, source) {
          if (!source || !['static','event','poll'].includes(source.type) || typeof source.loader !== 'function') throw new TypeError('Invalid UI data source');
          if (!rawViews.has(viewId)) throw new Error('Unknown view');
          let alive = true, active = false;
          if (dataBindings.size >= 16) throw new Error('Too many UI bindings');
          let id = 'data-' + (++nextRegistrationId);
          while (actionHandlers.has(id)) id = 'data-' + (++nextRegistrationId);
          const reload = async () => {
            if (!alive || active) return;
            active = true;
            try {
              const data = cloneJson(await source.loader(), MAX_VIEW_CHARS);
              if (!alive || !rawViews.has(viewId)) return;
              const view = materialize(rawViews.get(viewId));
              let found = 0;
              const patch = (node, depth = 0) => {
                if (depth > 10) throw new Error('UI data depth exceeded');
                if (node.id === nodeId) {
                  found++;
                  const field = { list: 'items', table: 'rows', chart: 'values', text: 'text', checkbox: 'checked', input: 'value', textarea: 'value', number: 'value', slider: 'value', color: 'value', datetime: 'value', select: 'value', progress: 'value', switch: 'checked', metric: 'value', alert: 'text', code: 'text' }[node.type];
                  if (!field) throw new Error('Unsupported dynamic UI node');
                  if (node.type === 'list') node.items = data;
                  else if (node.type === 'table') node.rows = data;
                  else if (node.type === 'chart') node.values = data;
                  else if (node.type === 'text' || node.type === 'alert' || node.type === 'code') node.text = data;
                  else if (node.type === 'checkbox' || node.type === 'switch') node.checked = data;
                  else if (['input','select','progress','textarea','number','slider','color','datetime','metric'].includes(node.type)) node.value = data;
                  else throw new Error('Unsupported dynamic UI node');
                }
                for (const key of ['children','fields']) for (const child of node[key] || []) patch(child, depth + 1);
                for (const key of ['tabs','sections']) for (const entry of node[key] || []) patch(entry.content, depth + 1);
              };
              patch(view.root);
              if (found !== 1) throw new Error('Dynamic node id must be unique');
              await request('ui.updateView', { view });
              views.set(viewId, view);
              const find = (node) => { if (node.id === nodeId) return node; for (const key of ['children','fields']) for (const child of node[key] || []) { const match = find(child); if (match) return match; } for (const key of ['tabs','sections']) for (const entry of node[key] || []) { const match = find(entry.content); if (match) return match; } };
              const target = find(view.root);
              const field = { list: 'items', table: 'rows', chart: 'values', text: 'text', checkbox: 'checked', input: 'value', select: 'value', progress: 'value' }[target.type];
              boundData.set(JSON.stringify([viewId, nodeId]), { field, value: data });
            } finally { active = false; }
          };
          let remove;
          if (source.type === 'event') remove = registerEvent('events.on', source.event, reload);
          else if (source.type === 'poll') {
            actionHandlers.set(id, reload);
            remove = subscribe('ui.bindPoll','ui.unbindPoll',{ id, intervalMs: source.intervalMs || 5000 },{ id }, () => actionHandlers.delete(id));
          } else remove = subscribe('ui.fragment','ui.fragment',{ id },{ id }, () => {});
          void reload().catch((error) => request('ui.dataError', { message: String(error.message || error).slice(0, 1024) }));
          const cleanup = () => { alive = false; dataBindings.delete(id); boundData.delete(JSON.stringify([viewId, nodeId])); return remove(); };
          dataBindings.set(id, { viewId, remove: cleanup });
          return cleanup;
        },
        registerView(view) {
          const copy = materialize(view);
          if (rawViews.size >= 32 && !rawViews.has(copy.id)) throw new Error('Too many plugin views');
          rawViews.set(copy.id, cloneJson(view, MAX_VIEW_CHARS));
          if (!copy || typeof copy.id !== 'string' || !copy.id) throw new TypeError('A view needs an id');
          views.set(copy.id, copy);
          return subscribe('ui.registerView', 'ui.removeView', { view: copy }, { id: copy.id }, () => { cancelViewBindings(copy.id); views.delete(copy.id); rawViews.delete(copy.id); });
        },
        async updateView(view) {
          const copy = materialize(view);
          if (rawViews.size >= 32 && !rawViews.has(copy.id)) throw new Error('Too many plugin views');
          rawViews.set(copy.id, cloneJson(view, MAX_VIEW_CHARS));
          if (!copy || typeof copy.id !== 'string' || !copy.id) throw new TypeError('A view needs an id');
          await request('ui.updateView', { view: copy });
          views.set(copy.id, copy);
        },
        async removeView(id) {
          const removed = await request('ui.removeView', { id });
          cancelViewBindings(id); views.delete(id); rawViews.delete(id);
          return removed;
        },
        compose(node) {
          const copy = cloneJson(node, MAX_VIEW_CHARS);
          const supported = ['text', 'badge', 'button', 'input', 'textarea', 'number', 'slider', 'color', 'datetime', 'select', 'checkbox', 'switch', 'progress', 'metric', 'alert', 'code', 'image', 'list', 'link', 'divider', 'group', 'card', 'grid', 'form', 'tabs', 'accordion', 'table', 'chart', 'include'];
          if (!copy || !supported.includes(copy.type)) throw new TypeError('Unsupported plugin UI node');
          return freezeDeep(copy);
        },
      }),
      i18n: Object.freeze({
        locale,
        availableLocales() { return Object.freeze(Object.keys(messages)); },
        t(key, values = {}) {
          const table = messages[locale] || {};
          const fallback = messages[localize.default_locale] || {};
          const template = typeof table[key] === 'string' ? table[key] : typeof fallback[key] === 'string' ? fallback[key] : key;
          return template.replace(/\\{([A-Za-z0-9_.-]+)\\}/g, (_match, name) => Object.prototype.hasOwnProperty.call(values, name) ? String(values[name]) : '{' + name + '}');
        },
      }),
      theme: Object.freeze({
        get() { return getThemeSnapshot(); },
        getColor(name) {
          const key = requireThemeKey(name);
          return getThemeSnapshot().then((snapshot) => Object.prototype.hasOwnProperty.call(snapshot.colors || {}, key) ? snapshot.colors[key] : undefined);
        },
        getToken(name) {
          const key = requireThemeKey(name);
          return getThemeSnapshot().then((snapshot) => Object.prototype.hasOwnProperty.call(snapshot.tokens || {}, key) ? snapshot.tokens[key] : undefined);
        },
        getButtonStyle() { return getThemeSnapshot().then((snapshot) => snapshot.buttonStyle); },
        getButtonLabels() { return getThemeSnapshot().then((snapshot) => snapshot.buttonLabels); },
        getLocale() { return getThemeSnapshot().then((snapshot) => snapshot.locale); },
        getFonts() { return getThemeSnapshot().then((snapshot) => snapshot.fonts); },
        normalizeColor(value, fallback) { return normalizeThemeColor(value, fallback); },
        contrastRatio(foreground, background) {
          const parse = (value) => {
            const normalized = parseThemeColor(value);
            if (!normalized) throw new TypeError('Colors must be #rgb or #rrggbb hex values');
            return [1, 3, 5].map((index) => parseInt(normalized.slice(index, index + 2), 16) / 255).map((channel) => channel <= 0.04045 ? channel / 12.92 : ((channel + 0.055) / 1.055) ** 2.4);
          };
          const luminance = (channels) => channels[0] * 0.2126 + channels[1] * 0.7152 + channels[2] * 0.0722;
          const first = luminance(parse(foreground)), second = luminance(parse(background));
          return (Math.max(first, second) + 0.05) / (Math.min(first, second) + 0.05);
        },
        register(definition) {
          const registrationId = 'theme-' + (++nextRegistrationId);
          return subscribe('theme.register', 'theme.unregister', { registration_id: registrationId, definition }, { registration_id: registrationId });
        },
        style: Object.freeze({
          set(scope, patch) { return request('theme.style.set', { scope, patch }); },
          reset(scope) { return request('theme.style.reset', { scope }); },
        }),
        slots: Object.freeze({
          set(slot, node) { return request('theme.slots.set', { slot, view: expand(cloneJson(node, MAX_VIEW_CHARS)) }); },
          reset(slot) { return request('theme.slots.reset', { slot }); },
        }),
        particles: Object.freeze({
          spawn(spec) { return request('theme.particles.spawn', { spec }); },
          burst(spec) { return request('theme.particles.burst', { spec }); },
          stop(id) { return request('theme.particles.stop', { id }); },
          stopAll() { return request('theme.particles.stopAll', {}); },
          active() { return request('theme.particles.active', {}).then((value) => value.ids || []); },
        }),
        sounds: Object.freeze({
          register(name, audio) { return request('theme.sounds.register', { name, audio }); },
          play(name, options) { return request('theme.sounds.play', { name, options: options || {} }); },
          list() { return request('theme.sounds.list', {}).then((value) => value.names || []); },
          unregister(name) { return request('theme.sounds.unregister', { name }); },
        }),
        cursor: Object.freeze({
          set(spec) { return request('theme.cursor.set', { spec }); },
          reset() { return request('theme.cursor.reset', {}); },
        }),
        wallpaper: Object.freeze({
          set(spec) { return request('theme.wallpaper.set', { spec }); },
          reset() { return request('theme.wallpaper.reset', {}); },
        }),
        effects: Object.freeze({
          set(spec) { return request('theme.effects.set', { spec }); },
          reset() { return request('theme.effects.reset', {}); },
        }),
        hud: Object.freeze({
          add(node, options) { return request('theme.hud.add', { view: expand(cloneJson(node, MAX_VIEW_CHARS)), options: options || {} }); },
          remove(id) { return request('theme.hud.remove', { id }); },
          list() { return request('theme.hud.list', {}).then((value) => value.widgets || []); },
        }),
        transitions: Object.freeze({
          set(preset) { return request('theme.transitions.set', { preset }); },
          reset() { return request('theme.transitions.reset', {}); },
        }),
        fonts: Object.freeze({
          register(name, font) { return request('theme.fonts.register', { name, font }); },
          unregister(name) { return request('theme.fonts.unregister', { name }); },
          list() { return request('theme.fonts.list', {}).then((value) => value.fonts || []); },
        }),
        tokens: Object.freeze({
          set(overrides) { return request('theme.tokens.set', { overrides }); },
          reset() { return request('theme.tokens.reset', {}); },
        }),
      }),
      actions: Object.freeze({
        register(definition, handler) { return registerHandler(actionHandlers, 'actions.register', 'actions.unregister', definition, handler); },
        async run(id, input) {
          const handler = actionHandlers.get(id);
          if (!handler) throw new Error('No plugin action is registered for ' + id);
          return await handler(input === undefined ? null : input);
        },
      }),
      events: Object.freeze({ on(event, listener) { return registerEvent('events.on', event, listener); }, listListeners() { return Object.freeze(Array.from(eventHandlers, ([event, listeners]) => Object.freeze({ event, count: listeners.size, listenerIds: Object.freeze(Array.from(listeners.keys())) }))); } }),
      storage: Object.freeze({
        get(key, fallback) { return request('storage.get', { key }).then((value) => value === undefined ? fallback : value); },
        set(key, value) { return request('storage.set', { key, value }); },
        remove(key) { return request('storage.remove', { key }); },
      }),
      config: Object.freeze({
        get(key, fallback) { return request('config.get', { key }).then((value) => value === undefined ? fallback : value); },
        set(key, value) { return request('config.set', { key, value }); },
        remove(key) { return request('config.remove', { key }); },
        readProjected(schemaId) { return request('config.readProjected', { schemaId }); },
      }),
      files: Object.freeze({
        list(scope, directory) { return request('files.list', { scope, directory: directory || '' }); },
        readText(scope, path) { return request('files.readText', { scope, path }); },
        writeText(scope, path, content) { return request('files.writeText', { scope, path, content }); },
        remove(scope, path) { return request('files.remove', { scope, path }); },
      }),
      http: Object.freeze({
        request(requestOptions) { return request('http.request', { request: requestOptions }); },
      }),
      database: Object.freeze({
        query(sql, parameters = []) { return request('database.query', { sql, parameters }); },
        execute(sql, parameters = []) { return request('database.execute', { sql, parameters }); },
      }),
      network: Object.freeze({
        fetchJson(url, requestOptions = {}) { return request('network.fetchJson', { url, request: requestOptions }); },
        resolve(host, port) { return request('network.resolve', port === undefined ? { host } : { host, port }); },
        ping(host, port, timeout_ms) { return request('network.ping', { host, port: port === undefined ? 25565 : port, timeout_ms: timeout_ms === undefined ? 3000 : timeout_ms }); },
        checkPort(host, port, timeout_ms) { return request('network.checkPort', { host, port: port === undefined ? 25565 : port, timeout_ms: timeout_ms === undefined ? 3000 : timeout_ms }); },
      }),
      instances: Object.freeze({
        list() { return request('instances.list'); },
        getProcessMetrics(instanceName) { return request('instances.getProcessMetrics', { instanceName }); },
      }),
      os: Object.freeze({
        openUrl(url) { return request('os.openUrl', { url }); },
      }),
      proxy: Object.freeze({
        listRoutes() { return request('proxy.listRoutes'); },
        saveRoutes(routes) { return request('proxy.saveRoutes', { routes }); },
        addRoute(route) { return request('proxy.addRoute', { route }); },
        removeRoute(routeId) { return request('proxy.removeRoute', { routeId }); },
      }),
      launcher: Object.freeze({
        dialogs: Object.freeze({
          alert(options) { return request('launcher.dialogs.alert', { options }); },
          confirm(options) { return request('launcher.dialogs.confirm', { options }); },
          prompt(options) { return request('launcher.dialogs.prompt', { options }); },
          choose(options) { return request('launcher.dialogs.choose', { options }); },
        }),
        servers: Object.freeze({
          list() { return request('launcher.servers.list'); },
          save(servers) { return request('launcher.servers.save', { servers }); },
          add(server) { return request('launcher.servers.add', { server }); },
          remove(id) { return request('launcher.servers.remove', { id }); },
        }),
        openExternal(url) { return request('launcher.openExternal', { url }); },
        selectedInstance() { return request('launcher.selectedInstance'); },
        on(event, listener) { return registerEvent('launcher.on', event, listener); },
      }),
      notifications: Object.freeze({
        show(options) { return request('notifications.show', { options }); },
        dismiss(id) { return request('notifications.dismiss', { id }); },
      }),
      commands: Object.freeze({
        register(definition, handler) { return registerHandler(commandHandlers, 'commands.register', 'commands.unregister', definition, handler); },
      }),
      shortcuts: Object.freeze({
        register(definition, handler) { return registerHandler(shortcutHandlers, 'shortcuts.register', 'shortcuts.unregister', definition, handler); },
      }),
    });
    globalThis[${c(t.start)}] = async () => {
      const entry = globalThis[${c(t.defaultExport)}];
      try { delete globalThis[${c(t.defaultExport)}]; } catch (_error) { globalThis[${c(t.defaultExport)}] = undefined; }
      const receiver = typeof entry === 'function' ? undefined : entry;
      const activate = typeof entry === 'function' ? entry : entry && entry.activate;
      if (typeof activate !== 'function') throw new TypeError('Plugin default export must be a function or an object with activate(api)');
      const result = await activate.call(receiver, api);
      if (typeof result === 'function') disposer = result;
      return 'null';
    };
    globalThis[${c(t.dispatch)}] = async (kind, id, payloadJson) => {
      const payload = JSON.parse(payloadJson);
      if (kind === 'event') {
        const listeners = eventHandlers.get(id);
        if (listeners) for (const listener of listeners.values()) await listener(payload);
        return 'null';
      }
      const handler = kind === 'action'
        ? actionHandlers.get(id)
        : kind === 'command'
          ? commandHandlers.get(id)
          : kind === 'shortcut'
            ? shortcutHandlers.get(id)
            : undefined;
      if (!handler) throw new Error('No plugin handler is registered for ' + id);
      const result = await handler(payload);
      const text = JSON.stringify(result === undefined ? null : result);
      if (typeof text !== 'string' || text.length > MAX_RPC_CHARS) throw new RangeError('Plugin result exceeds the size limit');
      return text;
    };
    globalThis[${c(t.dispose)}] = async () => {
      let failure;
      for (const binding of Array.from(dataBindings.values())) { try { await binding.remove(); } catch (error) { failure = error; } }
      if (disposer) {
        try { await disposer(); } catch (error) { failure = error; }
        disposer = undefined;
      }
      for (const unsubscribe of Array.from(subscriptions)) {
        try { await unsubscribe(); } catch (error) { if (!failure) failure = error; }
      }
      if (failure) throw failure;
      return 'null';
    };
    return 'ready';
  })()`}function be(e,t){if(!o)throw new Error("QuickJS context is unavailable");const r=o,n=x.get(e);if(!n)throw new Error("QuickJS internal function is unavailable");const i=t.map(s=>r.newString(s));try{const s=r.callFunction(n,r.undefined,...i);if(s.error)throw g(r,s.error);return s.value}finally{i.forEach(s=>s.dispose())}}async function ke(e){if(!o||!l)throw e.dispose(),new Error("QuickJS runtime is unavailable");const t=o;let r;try{r=t.resolvePromise(e)}finally{e.dispose()}M();const n=await r;if(n.error)throw g(t,n.error);return n.value}async function j(e,t){const r=o;if(!r)throw new Error("QuickJS context is unavailable");R();const n=be(e,t),i=await ke(n);try{if(r.typeof(i)!=="string")throw new Error("Plugin runtime returned a non-string result");return r.getString(i)}finally{i.dispose()}}async function qe(e){if(l||o||m)throw new Error("Plugin runtime can only be started once");if(f(e.source)>se)throw new Error("Plugin entrypoint exceeds the size limit");if(f(e.manifestJson)>w)throw new Error("Plugin manifest exceeds the size limit");const t=JSON.parse(e.manifestJson);if(!H(t))throw new Error("Plugin manifest must be a JSON object");l=(await re()).newRuntime(),l.setMemoryLimit(ne),l.setMaxStackSize(ie),l.setInterruptHandler(()=>(A+=1,d=d||A>ue||Date.now()>W,d)),l.setModuleLoader(u=>{throw new Error(`Plugin module imports are disabled: ${u.slice(0,128)}`)}),o=l.newContext(),he(o),me(o);const n={defaultExport:k("plugin_default"),start:k("plugin_start"),dispatch:k("plugin_dispatch"),dispose:k("plugin_dispose")};B=n.dispatch,D=n.dispose;const i=we(e.source,n.defaultExport);R();const s=o.evalCode(i,t.entrypoint||`plugin-${t.id}.js`,{type:"module"});if(s.error)throw g(o,s.error);s.value.dispose(),R();const a=o.evalCode(ve(e.manifestJson,n),"<plugin-api>",{type:"global"});if(a.error)throw g(o,a.error);a.value.dispose();for(const u of[n.start,n.dispatch,n.dispose])x.set(u,o.getProp(o.global,u));await j(n.start,[]),E=!0}function O(e,t,r){const n=JSON.stringify(t===void 0?null:t);if(typeof n!="string")throw new Error("Plugin result is not JSON serializable");if(f(n)>w)throw new Error("Plugin result exceeds the size limit");b({type:"result",requestId:e,ok:!0,resultJson:n,status:r})}function J(e,t,r=!1,n){b({type:"result",requestId:e,ok:!1,errorJson:I(t),fatal:r,status:n})}async function Ee(e){const t=q;q=e.requestId;try{await xe(e)}finally{q=t}}async function xe(e){if(e.type==="start"){try{await qe(e),O(e.requestId,null,"started")}catch(t){const r=t instanceof Error?t:new Error(String(t));T(r)||d?p(r):(J(e.requestId,r,!0),C())}return}if(e.type==="event"||e.type==="action"||e.type==="command"||e.type==="shortcut"){try{if(!E||!o)throw new Error("Plugin runtime is not active");const t=e.type==="event"?e.payloadJson:e.type==="action"?e.inputJson:e.type==="command"?e.argumentsJson:"null";if(f(t)>w)throw new Error("Plugin dispatch payload exceeds the size limit");JSON.parse(t);const r=e.type,n=e.type==="event"?e.event:e.type==="action"?e.actionId:e.type==="command"?e.commandId:e.shortcutId,i=await j(B,[r,n,t]);O(e.requestId,JSON.parse(i))}catch(t){const r=t instanceof Error?t:new Error(String(t));T(r)||d?p(r):J(e.requestId,r)}return}if(e.type==="stop"){let t;try{E&&o&&await j(D,[])}catch(r){t=r instanceof Error?r:new Error(String(r))}finally{C()}t?J(e.requestId,t,!1,"stopped"):O(e.requestId,null,"stopped")}}function Ie(e){const t=y.get(e.id);if(t){if(y.delete(e.id),!o||m){try{t.dispose()}catch{}return}if(f(e.replyJson)>w){p(new Error("Host-call reply exceeds the size limit"));return}try{JSON.parse(e.replyJson),v();const r=o.newString(e.replyJson);try{t.resolve(r)}finally{r.dispose()}M()}catch(r){try{t.dispose()}catch{}p(r)}}}function _e(e){if(!e||typeof e!="object"||typeof e.type!="string"){p(new Error("Invalid plugin worker message"));return}if(e.type==="host-call-result"){Ie(e);return}N=N.then(()=>Ee(e)).catch(t=>{p(t)})}U.onmessage=e=>_e(e.data);
