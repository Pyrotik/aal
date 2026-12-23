#define _GNU_SOURCE
#include <vulkan/vulkan.h>
#include <vulkan/vk_layer.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

/* AAL: Anti-Lag 1 style CPU frame pacing. Enabled per game via ~/.config/aal/games.conf */
#define RING 8
static int g_on = 0, g_depth = 2;
static VkInstance g_inst;
static PFN_vkGetInstanceProcAddr g_gipa;

typedef struct Dev {
  void *key; VkDevice dev; PFN_vkGetDeviceProcAddr gdpa;
  PFN_vkQueueSubmit submit; PFN_vkQueuePresentKHR present;
  PFN_vkAcquireNextImageKHR acq; PFN_vkAcquireNextImage2KHR acq2;
  PFN_vkCreateFence cf; PFN_vkWaitForFences wf; PFN_vkResetFences rf; PFN_vkDestroyFence df;
  PFN_vkDestroyDevice dd;
  VkFence ring[RING]; unsigned n; pthread_mutex_t mu; struct Dev *next;
} Dev;
static Dev *g_devs; static pthread_mutex_t g_mu = PTHREAD_MUTEX_INITIALIZER;
#define KEY(h) (*(void **)(h))
static Dev *find(void *h) {
  pthread_mutex_lock(&g_mu); Dev *d = g_devs;
  while (d && d->key != KEY(h)) d = d->next;
  pthread_mutex_unlock(&g_mu); return d;
}

static int matches(void) {
  if (getenv("AAL_FORCE")) return 1;
  const char *h = getenv("HOME"); if (!h) return 0;
  char path[512]; snprintf(path, sizeof path, "%s/.config/aal/games.conf", h);
  FILE *f = fopen(path, "r"); if (!f) return 0;
  char cmd[8192] = {0}; size_t n = 0; FILE *c = fopen("/proc/self/cmdline", "r");
  if (c) { n = fread(cmd, 1, sizeof cmd - 1, c); fclose(c); }
  for (size_t i = 0; i < n; i++) if (!cmd[i]) cmd[i] = ' ';
  const char *app = getenv("SteamAppId");
  char line[512]; int ok = 0;
  while (!ok && fgets(line, sizeof line, f)) {
    line[strcspn(line, "\r\n")] = 0;
    if (!strncmp(line, "depth:", 6)) g_depth = atoi(line + 6);
    else if (!strcmp(line, "all")) ok = 1;
    else if (!strncmp(line, "steam:", 6)) ok = app && !strcmp(line + 6, app);
    else if (!strncmp(line, "exe:", 4)) ok = line[4] && strcasestr(cmd, line + 4);
  }
  fclose(f); return ok;
}

static VkResult VKAPI_CALL aal_CreateInstance(const VkInstanceCreateInfo *ci, const VkAllocationCallbacks *a, VkInstance *out) {
  VkLayerInstanceCreateInfo *l = (VkLayerInstanceCreateInfo *)ci->pNext;
  while (l && !(l->sType == VK_STRUCTURE_TYPE_LOADER_INSTANCE_CREATE_INFO && l->function == VK_LAYER_LINK_INFO))
    l = (VkLayerInstanceCreateInfo *)l->pNext;
  if (!l) return VK_ERROR_INITIALIZATION_FAILED;
  PFN_vkGetInstanceProcAddr gipa = l->u.pLayerInfo->pfnNextGetInstanceProcAddr;
  l->u.pLayerInfo = l->u.pLayerInfo->pNext;
  PFN_vkCreateInstance create = (PFN_vkCreateInstance)gipa(NULL, "vkCreateInstance");
  VkResult r = create(ci, a, out); if (r) return r;
  g_gipa = gipa; g_inst = *out; g_on = matches();
  const char *e = getenv("AAL_DEPTH"); if (e) g_depth = atoi(e);
  if (g_depth < 1) g_depth = 1;
  if (g_depth > RING - 1) g_depth = RING - 1;
  if (getenv("AAL_DEBUG")) fprintf(stderr, "[AAL] pid %d: %s (depth %d)\n", getpid(), g_on ? "ENABLED" : "inactive", g_depth);
  return VK_SUCCESS;
}

static VkResult VKAPI_CALL aal_CreateDevice(VkPhysicalDevice pd, const VkDeviceCreateInfo *ci, const VkAllocationCallbacks *a, VkDevice *out) {
  VkLayerDeviceCreateInfo *l = (VkLayerDeviceCreateInfo *)ci->pNext;
  while (l && !(l->sType == VK_STRUCTURE_TYPE_LOADER_DEVICE_CREATE_INFO && l->function == VK_LAYER_LINK_INFO))
    l = (VkLayerDeviceCreateInfo *)l->pNext;
  if (!l) return VK_ERROR_INITIALIZATION_FAILED;
  PFN_vkGetInstanceProcAddr gipa = l->u.pLayerInfo->pfnNextGetInstanceProcAddr;
  PFN_vkGetDeviceProcAddr gdpa = l->u.pLayerInfo->pfnNextGetDeviceProcAddr;
  l->u.pLayerInfo = l->u.pLayerInfo->pNext;
  PFN_vkCreateDevice create = (PFN_vkCreateDevice)gipa(g_inst, "vkCreateDevice");
  VkResult r = create(pd, ci, a, out); if (r) return r;
  Dev *d = calloc(1, sizeof *d); d->key = KEY(*out); d->dev = *out; d->gdpa = gdpa;
  pthread_mutex_init(&d->mu, NULL);
#define L(f, n) d->f = (void *)gdpa(*out, n)
  L(submit, "vkQueueSubmit"); L(present, "vkQueuePresentKHR"); L(acq, "vkAcquireNextImageKHR");
  L(acq2, "vkAcquireNextImage2KHR"); L(cf, "vkCreateFence"); L(wf, "vkWaitForFences");
  L(rf, "vkResetFences"); L(df, "vkDestroyFence"); L(dd, "vkDestroyDevice");
  pthread_mutex_lock(&g_mu); d->next = g_devs; g_devs = d; pthread_mutex_unlock(&g_mu);
  return VK_SUCCESS;
}

static void VKAPI_CALL aal_DestroyDevice(VkDevice dev, const VkAllocationCallbacks *a) {
  Dev *d = find(dev);
  pthread_mutex_lock(&g_mu);
  for (Dev **p = &g_devs; *p; p = &(*p)->next) if (*p == d) { *p = d->next; break; }
  pthread_mutex_unlock(&g_mu);
  for (int i = 0; i < RING; i++) if (d->ring[i]) d->df(dev, d->ring[i], NULL);
  d->dd(dev, a); free(d);
}

/* After each present, queue an empty submit with a fence: it signals once all GPU work up to this frame is done. */
static VkResult VKAPI_CALL aal_Present(VkQueue q, const VkPresentInfoKHR *pi) {
  Dev *d = find(q); VkResult r = d->present(q, pi);
  if (!g_on || !d->submit || !d->cf) return r;
  pthread_mutex_lock(&d->mu);
  unsigned s = d->n % RING; int ok = 1;
  if (!d->ring[s]) { VkFenceCreateInfo fi = {VK_STRUCTURE_TYPE_FENCE_CREATE_INFO}; ok = d->cf(d->dev, &fi, NULL, &d->ring[s]) == VK_SUCCESS; }
  else if (d->wf(d->dev, 1, &d->ring[s], VK_TRUE, 50000000) == VK_SUCCESS) d->rf(d->dev, 1, &d->ring[s]);
  else ok = 0;
  if (ok) { d->submit(q, 0, NULL, d->ring[s]); d->n++; }
  pthread_mutex_unlock(&d->mu);
  return r;
}

/* Before the next frame starts, hold the CPU until the GPU is within g_depth frames. */
static void throttle(Dev *d) {
  if (!g_on || !d->wf) return;
  pthread_mutex_lock(&d->mu);
  VkFence f = VK_NULL_HANDLE;
  if (d->n >= (unsigned)g_depth) f = d->ring[(d->n - g_depth) % RING];
  pthread_mutex_unlock(&d->mu);
  if (f) d->wf(d->dev, 1, &f, VK_TRUE, 50000000);
}
static VkResult VKAPI_CALL aal_Acquire(VkDevice dev, VkSwapchainKHR sc, uint64_t t, VkSemaphore s, VkFence f, uint32_t *i) {
  Dev *d = find(dev); throttle(d); return d->acq(dev, sc, t, s, f, i);
}
static VkResult VKAPI_CALL aal_Acquire2(VkDevice dev, const VkAcquireNextImageInfoKHR *info, uint32_t *i) {
  Dev *d = find(dev); throttle(d); return d->acq2(dev, info, i);
}

#define HOOK(n, fn) if (!strcmp(name, n)) return (PFN_vkVoidFunction)fn
static PFN_vkVoidFunction VKAPI_CALL aal_GetDeviceProcAddr(VkDevice dev, const char *name) {
  HOOK("vkGetDeviceProcAddr", aal_GetDeviceProcAddr); HOOK("vkDestroyDevice", aal_DestroyDevice);
  Dev *d = find(dev); if (!d) return NULL;
  if (d->present) HOOK("vkQueuePresentKHR", aal_Present);
  if (d->acq) HOOK("vkAcquireNextImageKHR", aal_Acquire);
  if (d->acq2) HOOK("vkAcquireNextImage2KHR", aal_Acquire2);
  return d->gdpa(dev, name);
}
static PFN_vkVoidFunction VKAPI_CALL aal_GetInstanceProcAddr(VkInstance inst, const char *name) {
  HOOK("vkGetInstanceProcAddr", aal_GetInstanceProcAddr); HOOK("vkCreateInstance", aal_CreateInstance);
  HOOK("vkCreateDevice", aal_CreateDevice); HOOK("vkGetDeviceProcAddr", aal_GetDeviceProcAddr);
  return g_gipa ? g_gipa(inst, name) : NULL;
}
VKAPI_ATTR VkResult VKAPI_CALL vkNegotiateLoaderLayerInterfaceVersion(VkNegotiateLayerInterface *s) {
  s->loaderLayerInterfaceVersion = 2; s->pfnGetInstanceProcAddr = aal_GetInstanceProcAddr;
  s->pfnGetDeviceProcAddr = aal_GetDeviceProcAddr; s->pfnGetPhysicalDeviceProcAddr = NULL; return VK_SUCCESS;
}
