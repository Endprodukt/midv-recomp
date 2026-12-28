// Vulkan 1.1 backend (volk loader, classic render passes, one frame in flight)
#include "video_backend.h"

#include "volk.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <condition_variable>
#include <deque>
#include <memory>
#include <mutex>
#include <thread>
#include <unordered_map>

#include "../calltrace.h"
#ifndef _WIN32
#include "../platform/linux/window.h"
#endif
#include "spv_shaders.h"

// every Vulkan call of this file goes through the slow-call trace (calltrace.h)
#define vkAcquireNextImageKHR(...) traced_call("vkAcquireNextImageKHR", vkAcquireNextImageKHR, __VA_ARGS__)
#define vkAllocateCommandBuffers(...) traced_call("vkAllocateCommandBuffers", vkAllocateCommandBuffers, __VA_ARGS__)
#define vkAllocateDescriptorSets(...) traced_call("vkAllocateDescriptorSets", vkAllocateDescriptorSets, __VA_ARGS__)
#define vkAllocateMemory(...) traced_call("vkAllocateMemory", vkAllocateMemory, __VA_ARGS__)
#define vkBeginCommandBuffer(...) traced_call("vkBeginCommandBuffer", vkBeginCommandBuffer, __VA_ARGS__)
#define vkBindBufferMemory(...) traced_call("vkBindBufferMemory", vkBindBufferMemory, __VA_ARGS__)
#define vkBindImageMemory(...) traced_call("vkBindImageMemory", vkBindImageMemory, __VA_ARGS__)
#define vkCmdBeginRenderPass(...) (close_pass(), traced_call("vkCmdBeginRenderPass", vkCmdBeginRenderPass, __VA_ARGS__))
#define vkCmdBindDescriptorSets(...) traced_call("vkCmdBindDescriptorSets", vkCmdBindDescriptorSets, __VA_ARGS__)
#define vkCmdBindPipeline(...) traced_call("vkCmdBindPipeline", vkCmdBindPipeline, __VA_ARGS__)
#define vkCmdBindVertexBuffers(...) traced_call("vkCmdBindVertexBuffers", vkCmdBindVertexBuffers, __VA_ARGS__)
#define vkCmdClearAttachments(...) traced_call("vkCmdClearAttachments", vkCmdClearAttachments, __VA_ARGS__)
#define vkCmdClearColorImage(...) (close_pass(), traced_call("vkCmdClearColorImage", vkCmdClearColorImage, __VA_ARGS__))
#define vkCmdCopyBufferToImage(...) (close_pass(), traced_call("vkCmdCopyBufferToImage", vkCmdCopyBufferToImage, __VA_ARGS__))
#define vkCmdCopyImage(...) (close_pass(), traced_call("vkCmdCopyImage", vkCmdCopyImage, __VA_ARGS__))
#define vkCmdCopyImageToBuffer(...) (close_pass(), traced_call("vkCmdCopyImageToBuffer", vkCmdCopyImageToBuffer, __VA_ARGS__))
#define vkCmdDraw(...) traced_call("vkCmdDraw", vkCmdDraw, __VA_ARGS__)
#define vkCmdEndRenderPass(...) traced_call("vkCmdEndRenderPass", vkCmdEndRenderPass, __VA_ARGS__)
#define vkCmdPipelineBarrier(...) (close_pass(), traced_call("vkCmdPipelineBarrier", vkCmdPipelineBarrier, __VA_ARGS__))
#define vkCmdResetQueryPool(...) (close_pass(), traced_call("vkCmdResetQueryPool", vkCmdResetQueryPool, __VA_ARGS__))
#define vkCmdSetScissor(...) traced_call("vkCmdSetScissor", vkCmdSetScissor, __VA_ARGS__)
#define vkCmdSetViewport(...) traced_call("vkCmdSetViewport", vkCmdSetViewport, __VA_ARGS__)
#define vkCmdWriteTimestamp(...) traced_call("vkCmdWriteTimestamp", vkCmdWriteTimestamp, __VA_ARGS__)
#define vkCreateBuffer(...) traced_call("vkCreateBuffer", vkCreateBuffer, __VA_ARGS__)
#define vkCreateCommandPool(...) traced_call("vkCreateCommandPool", vkCreateCommandPool, __VA_ARGS__)
#define vkCreateDescriptorPool(...) traced_call("vkCreateDescriptorPool", vkCreateDescriptorPool, __VA_ARGS__)
#define vkCreateDescriptorSetLayout(...) traced_call("vkCreateDescriptorSetLayout", vkCreateDescriptorSetLayout, __VA_ARGS__)
#define vkCreateDevice(...) traced_call("vkCreateDevice", vkCreateDevice, __VA_ARGS__)
#define vkCreateFence(...) traced_call("vkCreateFence", vkCreateFence, __VA_ARGS__)
#define vkCreateFramebuffer(...) traced_call("vkCreateFramebuffer", vkCreateFramebuffer, __VA_ARGS__)
#define vkCreateGraphicsPipelines(...) traced_call("vkCreateGraphicsPipelines", vkCreateGraphicsPipelines, __VA_ARGS__)
#define vkCreateImage(...) traced_call("vkCreateImage", vkCreateImage, __VA_ARGS__)
#define vkCreateImageView(...) traced_call("vkCreateImageView", vkCreateImageView, __VA_ARGS__)
#define vkCreateInstance(...) traced_call("vkCreateInstance", vkCreateInstance, __VA_ARGS__)
#define vkCreatePipelineLayout(...) traced_call("vkCreatePipelineLayout", vkCreatePipelineLayout, __VA_ARGS__)
#define vkCreateQueryPool(...) traced_call("vkCreateQueryPool", vkCreateQueryPool, __VA_ARGS__)
#define vkCreateRenderPass(...) traced_call("vkCreateRenderPass", vkCreateRenderPass, __VA_ARGS__)
#define vkCreateSampler(...) traced_call("vkCreateSampler", vkCreateSampler, __VA_ARGS__)
#define vkCreateSemaphore(...) traced_call("vkCreateSemaphore", vkCreateSemaphore, __VA_ARGS__)
#define vkCreateShaderModule(...) traced_call("vkCreateShaderModule", vkCreateShaderModule, __VA_ARGS__)
#define vkCreateSwapchainKHR(...) traced_call("vkCreateSwapchainKHR", vkCreateSwapchainKHR, __VA_ARGS__)
#define vkCreateWin32SurfaceKHR(...) traced_call("vkCreateWin32SurfaceKHR", vkCreateWin32SurfaceKHR, __VA_ARGS__)
#define vkDestroyBuffer(...) traced_call("vkDestroyBuffer", vkDestroyBuffer, __VA_ARGS__)
#define vkDestroyCommandPool(...) traced_call("vkDestroyCommandPool", vkDestroyCommandPool, __VA_ARGS__)
#define vkDestroyDescriptorPool(...) traced_call("vkDestroyDescriptorPool", vkDestroyDescriptorPool, __VA_ARGS__)
#define vkDestroyDescriptorSetLayout(...) traced_call("vkDestroyDescriptorSetLayout", vkDestroyDescriptorSetLayout, __VA_ARGS__)
#define vkDestroyDevice(...) traced_call("vkDestroyDevice", vkDestroyDevice, __VA_ARGS__)
#define vkDestroyFence(...) traced_call("vkDestroyFence", vkDestroyFence, __VA_ARGS__)
#define vkDestroyFramebuffer(...) traced_call("vkDestroyFramebuffer", vkDestroyFramebuffer, __VA_ARGS__)
#define vkDestroyImage(...) traced_call("vkDestroyImage", vkDestroyImage, __VA_ARGS__)
#define vkDestroyImageView(...) traced_call("vkDestroyImageView", vkDestroyImageView, __VA_ARGS__)
#define vkDestroyInstance(...) traced_call("vkDestroyInstance", vkDestroyInstance, __VA_ARGS__)
#define vkDestroyPipeline(...) traced_call("vkDestroyPipeline", vkDestroyPipeline, __VA_ARGS__)
#define vkDestroyPipelineLayout(...) traced_call("vkDestroyPipelineLayout", vkDestroyPipelineLayout, __VA_ARGS__)
#define vkDestroyQueryPool(...) traced_call("vkDestroyQueryPool", vkDestroyQueryPool, __VA_ARGS__)
#define vkDestroyRenderPass(...) traced_call("vkDestroyRenderPass", vkDestroyRenderPass, __VA_ARGS__)
#define vkDestroySampler(...) traced_call("vkDestroySampler", vkDestroySampler, __VA_ARGS__)
#define vkDestroySemaphore(...) traced_call("vkDestroySemaphore", vkDestroySemaphore, __VA_ARGS__)
#define vkDestroyShaderModule(...) traced_call("vkDestroyShaderModule", vkDestroyShaderModule, __VA_ARGS__)
#define vkDestroySurfaceKHR(...) traced_call("vkDestroySurfaceKHR", vkDestroySurfaceKHR, __VA_ARGS__)
#define vkDestroySwapchainKHR(...) traced_call("vkDestroySwapchainKHR", vkDestroySwapchainKHR, __VA_ARGS__)
#define vkDeviceWaitIdle(...) traced_call("vkDeviceWaitIdle", vkDeviceWaitIdle, __VA_ARGS__)
#define vkEndCommandBuffer(...) (close_pass(), traced_call("vkEndCommandBuffer", vkEndCommandBuffer, __VA_ARGS__))
#define vkEnumeratePhysicalDevices(...) traced_call("vkEnumeratePhysicalDevices", vkEnumeratePhysicalDevices, __VA_ARGS__)
#define vkFreeMemory(...) traced_call("vkFreeMemory", vkFreeMemory, __VA_ARGS__)
#define vkGetBufferMemoryRequirements(...) traced_call("vkGetBufferMemoryRequirements", vkGetBufferMemoryRequirements, __VA_ARGS__)
#define vkGetDeviceQueue(...) traced_call("vkGetDeviceQueue", vkGetDeviceQueue, __VA_ARGS__)
#define vkGetImageMemoryRequirements(...) traced_call("vkGetImageMemoryRequirements", vkGetImageMemoryRequirements, __VA_ARGS__)
#define vkGetPhysicalDeviceMemoryProperties(...) traced_call("vkGetPhysicalDeviceMemoryProperties", vkGetPhysicalDeviceMemoryProperties, __VA_ARGS__)
#define vkGetPhysicalDeviceProperties(...) traced_call("vkGetPhysicalDeviceProperties", vkGetPhysicalDeviceProperties, __VA_ARGS__)
#define vkGetPhysicalDeviceQueueFamilyProperties(...) traced_call("vkGetPhysicalDeviceQueueFamilyProperties", vkGetPhysicalDeviceQueueFamilyProperties, __VA_ARGS__)
#define vkGetPhysicalDeviceSurfaceCapabilitiesKHR(...) traced_call("vkGetPhysicalDeviceSurfaceCapabilitiesKHR", vkGetPhysicalDeviceSurfaceCapabilitiesKHR, __VA_ARGS__)
#define vkGetPhysicalDeviceSurfaceFormatsKHR(...) traced_call("vkGetPhysicalDeviceSurfaceFormatsKHR", vkGetPhysicalDeviceSurfaceFormatsKHR, __VA_ARGS__)
#define vkGetPhysicalDeviceSurfacePresentModesKHR(...) traced_call("vkGetPhysicalDeviceSurfacePresentModesKHR", vkGetPhysicalDeviceSurfacePresentModesKHR, __VA_ARGS__)
#define vkGetPhysicalDeviceSurfaceSupportKHR(...) traced_call("vkGetPhysicalDeviceSurfaceSupportKHR", vkGetPhysicalDeviceSurfaceSupportKHR, __VA_ARGS__)
#define vkGetQueryPoolResults(...) traced_call("vkGetQueryPoolResults", vkGetQueryPoolResults, __VA_ARGS__)
#define vkGetSwapchainImagesKHR(...) traced_call("vkGetSwapchainImagesKHR", vkGetSwapchainImagesKHR, __VA_ARGS__)
#define vkMapMemory(...) traced_call("vkMapMemory", vkMapMemory, __VA_ARGS__)
#define vkQueuePresentKHR(...) traced_call("vkQueuePresentKHR", vkQueuePresentKHR, __VA_ARGS__)
#define vkQueueSubmit(...) traced_call("vkQueueSubmit", vkQueueSubmit, __VA_ARGS__)
#define vkResetCommandBuffer(...) traced_call("vkResetCommandBuffer", vkResetCommandBuffer, __VA_ARGS__)
#define vkResetFences(...) traced_call("vkResetFences", vkResetFences, __VA_ARGS__)
#define vkUnmapMemory(...) traced_call("vkUnmapMemory", vkUnmapMemory, __VA_ARGS__)
#define vkUpdateDescriptorSets(...) traced_call("vkUpdateDescriptorSets", vkUpdateDescriptorSets, __VA_ARGS__)
#define vkWaitForFences(...) traced_call("vkWaitForFences", vkWaitForFences, __VA_ARGS__)

namespace {

struct Params { float a[4]; float b[4]; float c[4]; };

#define VKCHECK(expr, msg)                                                          \
	do {                                                                            \
		VkResult r_ = (expr);                                                       \
		if (r_ != VK_SUCCESS) { err = std::string(msg) + " (VkResult " + std::to_string(int(r_)) + ")"; return false; } \
	} while (0)

struct Img { VkImage img = VK_NULL_HANDLE; VkDeviceMemory mem = VK_NULL_HANDLE; VkImageView view = VK_NULL_HANDLE; };
struct Buf { VkBuffer buf = VK_NULL_HANDLE; VkDeviceMemory mem = VK_NULL_HANDLE; uint8_t *map = nullptr; size_t size = 0; };

class VkBackend final : public IVideoBackend
{
public:
	const char *name() const override { return "Vulkan"; }

	bool init(HWND hwnd, const VideoOptions &opt, std::string &err) override
	{
		m_hwnd = hwnd;
		m_opt = opt;
		m_opt.scale = std::clamp(m_opt.scale, 1, 16);
		VKCHECK(volkInitialize(), "Vulkan loader (vulkan-1.dll) not found");

		VkApplicationInfo app{VK_STRUCTURE_TYPE_APPLICATION_INFO};
		app.pApplicationName = "Cruis'n USA PC";
		app.apiVersion = VK_API_VERSION_1_1;
#ifdef _WIN32
		const char *iext[] = {VK_KHR_SURFACE_EXTENSION_NAME, VK_KHR_WIN32_SURFACE_EXTENSION_NAME};
		const uint32_t iexts = 2;
#else
		const std::vector<const char *> wanted = midv_vulkan_extensions();   // (the window system's: X11's or Wayland's)
		const char *const *iext = wanted.data();
		const uint32_t iexts = uint32_t(wanted.size());
#endif
		VkInstanceCreateInfo ici{VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO};
		ici.pApplicationInfo = &app;
		ici.enabledExtensionCount = iexts;
		ici.ppEnabledExtensionNames = iext;
		VKCHECK(vkCreateInstance(&ici, nullptr, &m_inst), "vkCreateInstance");
		volkLoadInstance(m_inst);

#ifdef _WIN32
		VkWin32SurfaceCreateInfoKHR sci{VK_STRUCTURE_TYPE_WIN32_SURFACE_CREATE_INFO_KHR};
		sci.hinstance = GetModuleHandle(nullptr);
		sci.hwnd = hwnd;
		VKCHECK(vkCreateWin32SurfaceKHR(m_inst, &sci, nullptr, &m_surf), "vkCreateWin32SurfaceKHR");
#else
		if (!midv_vulkan_surface(hwnd, m_inst, &m_surf)) { err = "no Vulkan surface for the window"; return false; }
#endif

		// physical device: prefer discrete GPUs with a graphics+present queue
		uint32_t n = 0;
		vkEnumeratePhysicalDevices(m_inst, &n, nullptr);
		std::vector<VkPhysicalDevice> devs(n);
		vkEnumeratePhysicalDevices(m_inst, &n, devs.data());
		int best = -1;
		for (uint32_t i = 0; i < n; i++)
		{
			uint32_t qn = 0;
			vkGetPhysicalDeviceQueueFamilyProperties(devs[i], &qn, nullptr);
			std::vector<VkQueueFamilyProperties> qp(qn);
			vkGetPhysicalDeviceQueueFamilyProperties(devs[i], &qn, qp.data());
			for (uint32_t f = 0; f < qn; f++)
			{
				VkBool32 present = VK_FALSE;
				vkGetPhysicalDeviceSurfaceSupportKHR(devs[i], f, m_surf, &present);
				if ((qp[f].queueFlags & VK_QUEUE_GRAPHICS_BIT) && present)
				{
					VkPhysicalDeviceProperties pp;
					vkGetPhysicalDeviceProperties(devs[i], &pp);
					int score = pp.deviceType == VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU ? 2 : 1;
					// (tests: CRUISN_GPU, a part of the card's name - a run on the processor's own graphics)
					if (const char *want_gpu = std::getenv("CRUISN_GPU"); want_gpu && std::strstr(pp.deviceName, want_gpu)) score = 3;
					if (best < 0 || score > m_score)
					{
						best = int(i); m_score = score; m_qfam = f; m_pd = devs[i];
						std::snprintf(m_devname, sizeof(m_devname), "%s", pp.deviceName);
						m_limits = pp.limits;
					}
					break;
				}
			}
		}
		if (best < 0) { err = "no Vulkan device with graphics+present support"; return false; }
		vkGetPhysicalDeviceMemoryProperties(m_pd, &m_memprops);

		float prio = 1.0f;
		VkDeviceQueueCreateInfo qci{VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO};
		qci.queueFamilyIndex = m_qfam; qci.queueCount = 1; qci.pQueuePriorities = &prio;
		// (VK_KHR_present_id + VK_KHR_present_wait where the device has them: set_pace_by_display)
		const char *dext[3] = {VK_KHR_SWAPCHAIN_EXTENSION_NAME, nullptr, nullptr};
		uint32_t dext_n = 1;
		VkPhysicalDevicePresentWaitFeaturesKHR pwf{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PRESENT_WAIT_FEATURES_KHR};
		VkPhysicalDevicePresentIdFeaturesKHR pif{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PRESENT_ID_FEATURES_KHR};
		{
			uint32_t en = 0;
			vkEnumerateDeviceExtensionProperties(m_pd, nullptr, &en, nullptr);
			std::vector<VkExtensionProperties> ex(en);
			vkEnumerateDeviceExtensionProperties(m_pd, nullptr, &en, ex.data());
			bool id = false, wait = false;
			for (const auto &e : ex)
			{
				if (std::strcmp(e.extensionName, VK_KHR_PRESENT_ID_EXTENSION_NAME) == 0) id = true;
				if (std::strcmp(e.extensionName, VK_KHR_PRESENT_WAIT_EXTENSION_NAME) == 0) wait = true;
			}
			if (id && wait)
			{
				pif.pNext = &pwf;
				VkPhysicalDeviceFeatures2 f2{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2};
				f2.pNext = &pif;
				vkGetPhysicalDeviceFeatures2(m_pd, &f2);
				m_has_present_wait = pif.presentId && pwf.presentWait;
			}
			if (m_has_present_wait) { dext[dext_n++] = VK_KHR_PRESENT_ID_EXTENSION_NAME; dext[dext_n++] = VK_KHR_PRESENT_WAIT_EXTENSION_NAME; pif.pNext = &pwf; }
		}
		VkDeviceCreateInfo dci{VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO};
		if (m_has_present_wait) dci.pNext = &pif;
		dci.queueCreateInfoCount = 1; dci.pQueueCreateInfos = &qci;
		// (BC7 for texture packs; every desktop GPU has it)
		VkPhysicalDeviceFeatures have{}, want{};
		vkGetPhysicalDeviceFeatures(m_pd, &have);
		want.textureCompressionBC = have.textureCompressionBC;
		want.samplerAnisotropy = have.samplerAnisotropy;   // (texture packs)
		m_has_aniso = have.samplerAnisotropy != 0;
		want.depthClamp = have.depthClamp;   // (draw_depth: a quad's depth plane may leave 0..1 outside its outline)
		m_has_clamp = have.depthClamp != 0;
		m_has_bc = have.textureCompressionBC != 0;
		want.dualSrcBlend = have.dualSrcBlend;   // (Cruis'n Exotica: the Zeus 2's blend, a factor for the picture of its own)
		m_has_dual = have.dualSrcBlend != 0;
		dci.pEnabledFeatures = &want;
		dci.enabledExtensionCount = dext_n; dci.ppEnabledExtensionNames = dext;
		VKCHECK(vkCreateDevice(m_pd, &dci, nullptr, &m_dev), "vkCreateDevice");
		volkLoadDevice(m_dev);
		vkGetDeviceQueue(m_dev, m_qfam, 0, &m_q);

		if (m_limits.maxImageDimension2D < 16384) { err = "maxImageDimension2D < 16384"; return false; }

		VkCommandPoolCreateInfo cpi{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};
		cpi.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
		cpi.queueFamilyIndex = m_qfam;
		VKCHECK(vkCreateCommandPool(m_dev, &cpi, nullptr, &m_pool), "vkCreateCommandPool");
		VkCommandBufferAllocateInfo cai{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};
		cai.commandPool = m_pool; cai.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY; cai.commandBufferCount = 2;
		VKCHECK(vkAllocateCommandBuffers(m_dev, &cai, m_cbs), "vkAllocateCommandBuffers");
		VkFenceCreateInfo fi{VK_STRUCTURE_TYPE_FENCE_CREATE_INFO};
		VKCHECK(vkCreateFence(m_dev, &fi, nullptr, &m_fences[0]), "vkCreateFence");
		VKCHECK(vkCreateFence(m_dev, &fi, nullptr, &m_fences[1]), "vkCreateFence");
		VkSemaphoreCreateInfo si{VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO};
		VKCHECK(vkCreateSemaphore(m_dev, &si, nullptr, &m_sem_acq), "semaphore");
		VKCHECK(vkCreateSemaphore(m_dev, &si, nullptr, &m_sem_rel), "semaphore");

		if (!create_buffers(err)) return false;
		{
			VkQueryPoolCreateInfo qi{VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO};
			qi.queryType = VK_QUERY_TYPE_TIMESTAMP; qi.queryCount = 4;
			if (m_limits.timestampComputeAndGraphics && vkCreateQueryPool(m_dev, &qi, nullptr, &m_qpool) != VK_SUCCESS) m_qpool = VK_NULL_HANDLE;
		}
		select_slot(0);
		if (!create_static_images(err)) return false;
		if (!create_samplers(err)) return false;
		if (!create_render_passes(err)) return false;
		if (!create_descriptors(err)) return false;
		if (!create_pipelines(err)) return false;
		if (!create_pages(err)) return false;
		RECT r; GetClientRect(hwnd, &r);
		m_win_w = std::max<int>(r.right, 1); m_win_h = std::max<int>(r.bottom, 1);
		if (!create_swapchain(err)) return false;
		return true;
	}

	void shutdown() override
	{
		if (!m_dev) return;
		vkDeviceWaitIdle(m_dev);
		destroy_swapchain();
		destroy_pages();
		for (Img *i : {&m_tex_ram, &m_tex_pal, &m_tex_ovl, &m_repl, &m_ref, &m_bezel_img, &m_ztex_wave, &m_ztex_pal, &m_ztex_blit}) destroy_img(*i);
		for (Repl &r : m_repl_more) destroy_img(r.img);
		for (VkPipeline &zp : m_pipe_zeus) vkDestroyPipeline(m_dev, zp, nullptr);
		vkDestroyPipeline(m_dev, m_pipe_zblit, nullptr);
		voodoo_destroy();
		for (MenuTex &t : m_menu_tex) destroy_img(t.img);
		m_menu_tex.clear(); m_menu_cmds.clear();
		if (m_menu_dpool) vkDestroyDescriptorPool(m_dev, m_menu_dpool, nullptr);
		m_menu_dpool = VK_NULL_HANDLE;
		vkDestroyPipeline(m_dev, m_pipe_menu, nullptr);
		m_pipe_menu = VK_NULL_HANDLE;
		for (Buf *b : {&m_instbuf, &m_stage, &m_ubo, &m_menu_vb[0], &m_menu_vb[1], &m_menu_ib[0], &m_menu_ib[1]}) destroy_buf(*b);
		vkDestroySampler(m_dev, m_samp_nearest, nullptr);
		vkDestroySampler(m_dev, m_samp_rep, nullptr);
		vkDestroySampler(m_dev, m_samp_linear, nullptr);
		vkDestroyPipeline(m_dev, m_pipe_quad, nullptr);
		vkDestroyPipeline(m_dev, m_pipe_quad_blend, nullptr);
		vkDestroyPipeline(m_dev, m_pipe_occ, nullptr);
		vkDestroyPipeline(m_dev, m_pipe_quad_late, nullptr);
		vkDestroyPipeline(m_dev, m_pipe_quad_late_occ, nullptr);
		vkDestroyPipeline(m_dev, m_pipe_quad_late_order, nullptr);
		vkDestroyPipeline(m_dev, m_pipe_quad_where, nullptr);
		vkDestroyPipeline(m_dev, m_pipe_occ_always, nullptr);
		vkDestroyPipeline(m_dev, m_pipe_present, nullptr);
		vkDestroyPipeline(m_dev, m_pipe_ovl, nullptr);
		vkDestroyPipeline(m_dev, m_pipe_smask, nullptr);
		vkDestroyPipeline(m_dev, m_pipe_scomp, nullptr);
		vkDestroyPipeline(m_dev, m_pipe_sblur, nullptr);
		vkDestroyRenderPass(m_dev, m_rp_mask, nullptr);
		vkDestroyRenderPass(m_dev, m_rp_maskl, nullptr);
		vkDestroyPipelineLayout(m_dev, m_pl, nullptr);
		vkDestroyDescriptorPool(m_dev, m_dpool, nullptr);
		vkDestroyDescriptorSetLayout(m_dev, m_dsl, nullptr);
		vkDestroyRenderPass(m_dev, m_rp_page, nullptr);
		vkDestroyRenderPass(m_dev, m_rp_swap, nullptr);
		vkDestroySemaphore(m_dev, m_sem_acq, nullptr);
		vkDestroySemaphore(m_dev, m_sem_rel, nullptr);
		if (m_qpool) vkDestroyQueryPool(m_dev, m_qpool, nullptr);
		vkDestroyFence(m_dev, m_fences[0], nullptr);
		vkDestroyFence(m_dev, m_fences[1], nullptr);
		vkDestroyCommandPool(m_dev, m_pool, nullptr);
		vkDestroyDevice(m_dev, nullptr);
		vkDestroySurfaceKHR(m_inst, m_surf, nullptr);
		vkDestroyInstance(m_inst, nullptr);
		m_dev = VK_NULL_HANDLE;
	}

	void resize(int w, int h) override
	{
		w = std::max(w, 1); h = std::max(h, 1);
		if (w != m_win_w || h != m_win_h) { m_win_w = w; m_win_h = h; m_sc_dirty = true; }
	}

	void set_options(const VideoOptions &o) override
	{
		std::string err;
		bool rescale = std::clamp(o.scale, 1, 16) != m_opt.scale || o.wide_margin != m_opt.wide_margin || mask_scale(o) != mask_scale(m_opt) || o.interpolate != m_opt.interpolate;
		bool revsync = o.vsync != m_opt.vsync;
		bool resamp = o.smooth_output != m_opt.smooth_output;
		m_opt = o;
		m_opt.scale = std::clamp(m_opt.scale, 1, 16);
		if (rescale) { vkDeviceWaitIdle(m_dev); destroy_pages(); create_pages(err); }
		if (resamp) write_present_sets();
		if (revsync) m_sc_dirty = true;
	}

	// ---- uploads -------------------------------------------------------------------------------

	void upload_palette(const uint32_t *argb, int first, int last) override
	{
		CallPhase ph("palette", 0, ((last >> 8) - (first >> 8) + 1) * 1024);
		int r0 = first >> 8, r1 = last >> 8;
		copy_rows_to_image(m_tex_pal, argb + r0 * 256, 256 * 4, 256, r0, r1 - r0 + 1);
	}

	bool init_replacements(int w, int h, int layers, bool bc7, int ref_w, int ref_h, int mips, int set) override
	{
		if (set > 0 && set < kReplSets)
		{
			Repl &r = m_repl_more[set - 1];
			submit_wait();
			vkDeviceWaitIdle(m_dev);
			destroy_img(r.img);
			std::string err;
			bool ok = (!bc7 || m_has_bc) && make_array_image(r.img, w, h, layers, err, bc7 ? VK_FORMAT_BC7_UNORM_BLOCK : VK_FORMAT_R8G8B8A8_UNORM, std::max(1, mips));
			if (!ok) { destroy_img(r.img); if (!make_array_image(r.img, 1, 1, 1, err)) return false; }
			r.w = ok ? w : 0; r.h = ok ? h : 0; r.mips = ok ? std::max(1, mips) : 1; r.bc7 = ok && bc7;
			first_layout(r.img, r.mips, ok ? layers : 1);
			submit_wait();
			rewrite_sets();
			return ok;
		}
		m_repl_mips = std::max(1, mips);
		submit_wait();
		vkDeviceWaitIdle(m_dev);
		destroy_img(m_repl); destroy_img(m_ref);
		std::string err;
		m_repl_bc7 = bc7;
		if ((bc7 && !m_has_bc) || !make_array_image(m_repl, w, h, layers, err, bc7 ? VK_FORMAT_BC7_UNORM_BLOCK : VK_FORMAT_R8G8B8A8_UNORM, m_repl_mips) ||
		    !make_array_image(m_ref, ref_w, ref_h, layers, err))
		{
			destroy_img(m_repl); destroy_img(m_ref);
			make_array_image(m_repl, 1, 1, 1, err); make_array_image(m_ref, 1, 1, 1, err);
			m_repl_w = m_repl_h = m_ref_w = m_ref_h = 0; m_repl_bc7 = false; m_repl_mips = 1;
		}
		else { m_repl_w = w; m_repl_h = h; m_ref_w = ref_w; m_ref_h = ref_h; }
		first_layout(m_repl, m_repl_mips, m_repl_w ? layers : 1);
		first_layout(m_ref, 1, m_repl_w ? layers : 1);
		submit_wait();
		rewrite_sets();
		return m_repl_w > 0;
	}

	// a new array image to the layout the shaders read
	void first_layout(const Img &im, int mips, int layers)
	{
		begin_cb();
		VkImageMemoryBarrier b{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER};
		b.oldLayout = VK_IMAGE_LAYOUT_UNDEFINED; b.newLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
		b.dstAccessMask = VK_ACCESS_SHADER_READ_BIT;
		b.srcQueueFamilyIndex = b.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
		b.image = im.img; b.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, uint32_t(mips), 0, uint32_t(layers)};
		vkCmdPipelineBarrier(m_cb, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, 0, 0, nullptr, 0, nullptr, 1, &b);
	}

	// one layer of an array image through the staging buffer, in bands that fit it (a layer of 1024 x 4096 RGBA8 is half a
	// slot's share of it); `row` = bytes per row of pixels: RGBA8 four per pixel, BC7 sixteen per block of 4 x 4, i.e. one
	void upload_layer(Img &im, int w, int h, size_t row, int layer, const uint8_t *data, int level = 0)
	{
		begin_cb();
		VkImageSubresourceRange rg{VK_IMAGE_ASPECT_COLOR_BIT, uint32_t(level), 1, uint32_t(layer), 1};
		VkImageMemoryBarrier b{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER};
		b.srcQueueFamilyIndex = b.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
		b.image = im.img; b.subresourceRange = rg;
		b.oldLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL; b.newLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
		b.srcAccessMask = VK_ACCESS_SHADER_READ_BIT; b.dstAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
		vkCmdPipelineBarrier(m_cb, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0, nullptr, 0, nullptr, 1, &b);
		const int band = std::max(4, int(std::min<size_t>(size_t(h), (STAGE_BYTES / 2) / row)) & ~3);
		for (int y = 0; y < h; y += band)
		{
			const int rows = std::min(band, h - y);
			const size_t bytes = row * size_t(rows);
			if (m_stage_off + bytes > m_stage_end)
			{   // (the image stays in the transfer layout across the submit)
				submit_wait(); begin_cb();
			}
			std::memcpy(m_stage.map + m_stage_off, data + row * size_t(y), bytes);
			VkBufferImageCopy c{};
			c.bufferOffset = m_stage_off;
			c.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, uint32_t(level), uint32_t(layer), 1};
			c.imageOffset = {0, y, 0};
			c.imageExtent = {uint32_t(w), uint32_t(rows), 1};
			vkCmdCopyBufferToImage(m_cb, m_stage.buf, im.img, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &c);
			m_stage_off += (bytes + 255) & ~size_t(255);
		}
		b.oldLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL; b.newLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
		b.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT; b.dstAccessMask = VK_ACCESS_SHADER_READ_BIT;
		vkCmdPipelineBarrier(m_cb, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, 0, 0, nullptr, 0, nullptr, 1, &b);
	}

	void upload_replacement(int layer, const uint8_t *data, int set) override
	{
		if (set > 0 && set < kReplSets)
		{
			Repl &r = m_repl_more[set - 1];
			for (int l = 0; l < r.mips && r.w > 0; l++)
			{
				const int w = r.w >> l, h = r.h >> l;
				upload_layer(r.img, w, h, size_t(w) * (r.bc7 ? 1 : 4), layer, data, l);
				data += size_t(w) * h * (r.bc7 ? 1 : 4);
			}
			return;
		}
		const size_t row = size_t(m_repl_w) * (m_repl_bc7 ? 1 : 4);
		CallPhase ph("replace", layer, (long long)(row * size_t(m_repl_h)));
		if (m_repl_w <= 0) return;
		for (int l = 0; l < m_repl_mips; l++)
		{
			const int w = m_repl_w >> l, h = m_repl_h >> l;
			upload_layer(m_repl, w, h, size_t(w) * (m_repl_bc7 ? 1 : 4), layer, data, l);
			data += size_t(w) * h * (m_repl_bc7 ? 1 : 4);
		}
	}

	void upload_reference(int layer, const uint8_t *rgba) override
	{
		CallPhase ph("reference", layer, (long long)m_ref_w * m_ref_h * 4);
		if (m_ref_w <= 0) return;
		upload_layer(m_ref, m_ref_w, m_ref_h, size_t(m_ref_w) * 4, layer, rgba);
	}

	void upload_texture_rows(const uint8_t *ram, int first, int last) override
	{
		CallPhase ph("textures", 0, (last - first + 1) * 256);
		copy_rows_to_image(m_tex_ram, ram + size_t(first) * 256, 256, 256, first, last - first + 1);
	}

	void clear_margins(int page) override
	{
		CallPhase ph("margins", page);
		if (m_opt.wide_margin <= 0) return;
		begin_cb();
		begin_page_pass(page);
		const uint32_t m = uint32_t(m_opt.wide_margin * m_opt.scale);
		VkClearAttachment ca{VK_IMAGE_ASPECT_COLOR_BIT, 0, {}};
		ca.clearValue.color = {{0, 0, 0, 1}};
		VkClearRect r[2]{};
		r[0].rect = {{0, 0}, {m, uint32_t(page_h())}};
		r[1].rect = {{int32_t(uint32_t(page_w()) - m), 0}, {m, uint32_t(page_h())}};
		r[0].layerCount = r[1].layerCount = 1;
		vkCmdClearAttachments(m_cb, 1, &ca, 2, r);
		end_page_pass();
	}

	void set_overlay_offsets(int l, int c, int r) override { m_ovl_off[0] = l; m_ovl_off[1] = c; m_ovl_off[2] = r; }
	void set_pillarbox(bool on) override { m_pillar = on; }
	bool m_pillar = false;
	void set_bezel(const Bezel *b) override
	{
		if (m_bezel_img.img) { vkDeviceWaitIdle(m_dev); destroy_img(m_bezel_img); }
		m_bezel = Bezel{};
		if (!b || b->rgba.empty()) return;
		std::string err;
		if (!make_image(m_bezel_img, b->w, b->h, VK_FORMAT_R8G8B8A8_UNORM, VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT, err)) { m_bezel_img = Img{}; return; }
		m_bezel.w = b->w; m_bezel.h = b->h; m_bezel.sx = b->sx; m_bezel.sy = b->sy; m_bezel.sw = b->sw; m_bezel.sh = b->sh;   // (not its pixels)
		begin_cb();
		barrier(m_bezel_img.img, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT,
		        VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, 0, VK_ACCESS_SHADER_READ_BIT);
		upload_layer(m_bezel_img, b->w, b->h, size_t(b->w) * 4, 0, b->rgba.data());
		write_set(m_set_bezel, m_bezel_img.view, m_samp_linear, m_tex_pal.view, m_samp_nearest);
	}
	Img m_bezel_img;
	Bezel m_bezel;   // (the screen's place and the size; the pixels are in m_bezel_img)

	// ---- the application's own drawing over the finished picture (the options menu, IVideoBackend::MenuDraw) --------
	// The draw lists are kept and drawn at the end of every present, in the swapchain's pass, until they are taken back.
	// The menu's pictures (the font, the logo, the bezels' thumbnails) are images with a descriptor set each, from a pool
	// of their own.
	bool menu_supported() const override { return m_pipe_menu != VK_NULL_HANDLE; }
	uintptr_t menu_texture(const uint8_t *rgba, int w, int h) override
	{
		if (!m_dev || !rgba || w <= 0 || h <= 0) return 0;
		if (m_menu_dpool == VK_NULL_HANDLE)
		{
			VkDescriptorPoolSize ps[2] = {{VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 4 * kMenuTextures}, {VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC, kMenuTextures}};
			VkDescriptorPoolCreateInfo pi{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};
			pi.flags = VK_DESCRIPTOR_POOL_CREATE_FREE_DESCRIPTOR_SET_BIT;
			pi.maxSets = kMenuTextures; pi.poolSizeCount = 2; pi.pPoolSizes = ps;
			if (vkCreateDescriptorPool(m_dev, &pi, nullptr, &m_menu_dpool) != VK_SUCCESS) { m_menu_dpool = VK_NULL_HANDLE; return 0; }
		}
		size_t slot = 0;
		while (slot < m_menu_tex.size() && m_menu_tex[slot].img.img) slot++;
		if (slot >= kMenuTextures) return 0;
		if (slot == m_menu_tex.size()) m_menu_tex.push_back(MenuTex{});
		MenuTex &t = m_menu_tex[slot];
		std::string err;
		if (!make_image(t.img, w, h, VK_FORMAT_R8G8B8A8_UNORM, VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT, err)) { destroy_img(t.img); return 0; }
		VkDescriptorSetAllocateInfo ai{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};
		ai.descriptorPool = m_menu_dpool; ai.descriptorSetCount = 1; ai.pSetLayouts = &m_dsl;
		if (vkAllocateDescriptorSets(m_dev, &ai, &t.set) != VK_SUCCESS) { destroy_img(t.img); t = MenuTex{}; return 0; }
		begin_cb();
		barrier(t.img.img, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT,
		        VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, 0, VK_ACCESS_SHADER_READ_BIT);
		upload_layer(t.img, w, h, size_t(w) * 4, 0, rgba);
		write_set(t.set, t.img.view, m_samp_linear, m_tex_pal.view, m_samp_nearest);
		return uintptr_t(slot + 1);
	}
	void menu_texture_free(uintptr_t texture) override
	{
		if (!m_dev || texture == 0 || texture > m_menu_tex.size() || !m_menu_tex[texture - 1].img.img) return;
		MenuTex &t = m_menu_tex[texture - 1];
		// (nothing recorded or on its way may still use it)
		for (MenuCmd &c : m_menu_cmds) if (c.texture == texture) c.index_count = 0;
		submit_wait();
		vkDeviceWaitIdle(m_dev);
		vkFreeDescriptorSets(m_dev, m_menu_dpool, 1, &t.set);
		destroy_img(t.img);
		t = MenuTex{};
	}
	void set_menu(const MenuDraw *d) override
	{
		m_menu_cmds.clear();
		if (!d || d->cmd_count <= 0 || d->vertex_count <= 0 || d->index_count <= 0 || !(d->width > 0) || !(d->height > 0)) return;
		const uint8_t *v = static_cast<const uint8_t *>(d->vertices);
		m_menu_vtx.assign(v, v + size_t(d->vertex_count) * kMenuCorner);
		m_menu_idx.assign(d->indices, d->indices + d->index_count);
		m_menu_cmds.assign(d->cmds, d->cmds + d->cmd_count);
		m_menu_w = d->width; m_menu_h = d->height;
	}
	// the window's picture: one more present, its swapchain image copied before it is handed over
	bool read_window(std::vector<uint32_t> &out, int &w, int &h) override
	{
		if (!m_sc || !m_sc_readable || m_last_vis_w <= 0) return false;
		m_grab = true;
		m_grab_px.clear();
		present(m_last_vis_w, m_last_vis_h);
		m_grab = false;
		if (m_grab_px.empty()) return false;
		out.swap(m_grab_px);
		w = m_grab_w; h = m_grab_h;
		return true;
	}
	static constexpr size_t kMenuTextures = 256, kMenuCorner = 20;
	struct MenuTex { Img img; VkDescriptorSet set = VK_NULL_HANDLE; };
	std::vector<MenuTex> m_menu_tex;
	VkDescriptorPool m_menu_dpool = VK_NULL_HANDLE;
	VkPipeline m_pipe_menu = VK_NULL_HANDLE;
	std::vector<uint8_t> m_menu_vtx;
	std::vector<uint16_t> m_menu_idx;
	std::vector<MenuCmd> m_menu_cmds;
	float m_menu_w = 0, m_menu_h = 0;
	Buf m_menu_vb[2], m_menu_ib[2];   // (a pair for each of the two frames that can be on their way)
	bool m_sc_readable = false, m_grab = false;
	std::vector<uint32_t> m_grab_px;
	int m_grab_w = 0, m_grab_h = 0, m_last_vis_w = 0, m_last_vis_h = 0;
	// the menu's corners and indices into this frame's buffers (host memory: no command); false: nothing to draw
	bool menu_buffers()
	{
		if (m_menu_cmds.empty() || m_pipe_menu == VK_NULL_HANDLE) return false;
		Buf &vb = m_menu_vb[m_slot], &ib = m_menu_ib[m_slot];
		std::string err;
		const size_t vbytes = m_menu_vtx.size(), ibytes = m_menu_idx.size() * sizeof(uint16_t);
		if (vb.size < vbytes) { destroy_buf(vb); if (!make_buffer(vb, vbytes + vbytes / 2, VK_BUFFER_USAGE_VERTEX_BUFFER_BIT, true, err)) { destroy_buf(vb); return false; } }
		if (ib.size < ibytes) { destroy_buf(ib); if (!make_buffer(ib, ibytes + ibytes / 2, VK_BUFFER_USAGE_INDEX_BUFFER_BIT, true, err)) { destroy_buf(ib); return false; } }
		std::memcpy(vb.map, m_menu_vtx.data(), vbytes);
		std::memcpy(ib.map, m_menu_idx.data(), ibytes);
		return true;
	}
	VkDescriptorSet m_set_bezel = VK_NULL_HANDLE;

	void upload_overlay(int page, const uint16_t *layer, int first, int last) override
	{
		CallPhase ph("overlay", page, (last - first + 1) * 1024);
		copy_rows_to_image(m_tex_ovl, layer + size_t(first) * 512, 512 * 2, 512, first, last - first + 1);
		begin_cb();
		{
			// thirds only in the top and bottom bands; the middle band is placed as a whole (text there is not cut apart)
			static const int cut[4] = {0, 171, 341, 512};
			static const int band[4] = {0, kHudBandTop, kHudBandBottom, 512};
			const float W = page_w_px();
			for (int b = 0; b < 3; b++)
				for (int k = 0; k < 3; k++)
				{
					const int off = b == 1 ? m_ovl_off[1] : m_ovl_off[k];
					float x0 = float(cut[k] + off), x1 = float(cut[k + 1] + off);
					float y0 = -1 + 2 * float(band[b]) / 512.0f, y1 = -1 + 2 * float(band[b + 1]) / 512.0f;
					draw_rect_pass(page, m_pipe_ovl, m_set_ovl, Params{{-1 + 2 * x0 / W, y0, -1 + 2 * x1 / W, y1}, {float(cut[k]) / 512.0f, float(band[b]) / 512.0f, float(cut[k + 1]) / 512.0f, float(band[b + 1]) / 512.0f}, {0, 0, 0, 0}});
				}
		}
	}

	// what draw() leaves out: the margins of a page drawn for the 4:3 picture, and the rows below the picture. A few arcade
	// pixels beyond the picture are drawn all the same, for the output filters that read past its edge
	static constexpr int kCropSlack = 8;
	bool m_page_cropped[3] = {false, false, false}, m_disp_cropped = false;
	int m_vis_rows = 512;
	// depth = place in the drawing order (see occlude): 2^22 steps of the depth buffer, then the buffer starts over
	static constexpr unsigned kDepthSteps = 1u << 22;
	static constexpr float kDepthStep = 1.0f / float(kDepthSteps);
	unsigned m_depth_next[3] = {1, 1, 1}, m_occ_base[3] = {0, 0, 0};
	int m_occ_left[3] = {0, 0, 0};         // announced quads (occlude) not drawn yet
	static constexpr float kOccluderArea = 4096.0f;   // bounding box, in arcade pixels: smaller quads are not worth a draw of their own
	std::vector<GpuQuad> m_occ;

	// the next `count` places in the page's drawing order
	unsigned depth_take(int p, int count)
	{
		if (m_depth_next[p] + unsigned(count) >= kDepthSteps)
		{
			begin_page_pass(p);
			VkClearAttachment ca{VK_IMAGE_ASPECT_DEPTH_BIT, 0, {}};
			ca.clearValue.depthStencil = {0.0f, 0};
			VkClearRect r{{{0, 0}, {uint32_t(page_w()), uint32_t(page_h())}}, 0, 1};
			vkCmdClearAttachments(m_cb, 1, &ca, 1, &r);
			end_page_pass();
			m_depth_next[p] = 1;
		}
		const unsigned base = m_depth_next[p];
		m_depth_next[p] += unsigned(count);
		return base;
	}

	// one pass of quads over the page: the occluders into the depth buffer (occl), or the quads themselves from place
	// `base`. where (draw_where): 1 the quads, passing where the depth buffer has their place or a later one; 2 its mask,
	// all at place `base` over their whole outline; 3 its cover, the occluders written whatever is stored
	void quad_pass(int page, const GpuQuad *q, int count, unsigned base, bool occl, int where = 0)
	{
		// Only what the monitor shows is shaded. The game's 2D scenes are made of quads far larger than the picture (the masks
		// around the next track's logo reach from -456 to 967), and on a wide page with 512 rows every one of them was shaded
		// across the margins and the 112 rows below the picture as well: twice the work for parts no one sees, in exactly the
		// scenes that took longer than a refresh at 8x. While the 4:3 picture is shown (set_pillarbox) the margins are left
		// out; the page remembers that, and a page drawn this way is shown as 4:3 whatever is asked at that moment.
		const bool crop = m_pillar && m_opt.keep_aspect && m_opt.wide_margin > kCropSlack;
		const int cx = crop ? (m_opt.wide_margin - kCropSlack) * m_opt.scale : 0;
		const int ch = std::min(512, m_vis_rows + kCropSlack) * m_opt.scale;
		m_page_cropped[pidx(page)] = crop;
		const VkRect2D sc{{cx, 0}, {uint32_t(page_w() - 2 * cx), uint32_t(ch)}};
		const size_t stride = sizeof(GpuQuad);
		for (int done = 0; done < count;)
		{
			size_t room = (m_inst_end - m_instbuf_off) / stride;
			if (room < 256) { CallPhase full("inst-full"); submit_wait(); begin_cb(); continue; }
			int n = int(std::min<size_t>(size_t(count - done), room));
			// (A run of pictures with a checkerboard of their own - bit 16 of the texture base, MidVUnit::gpu_add_quad - is
			// blended: the shader gives the board half strength. Everything else as before, without.)
			const bool plain = !occl && where == 0, blend = plain && (q[done].texbase & 0x10000u) != 0;
			if (plain)
			{
				int k = 1;
				while (k < n && ((q[done + k].texbase & 0x10000u) != 0) == blend) k++;
				n = k;
			}
			// (half a step above the quad's own place: its own entry in the depth buffer must not hide it)
			Params p{{m_opt.filter_textures ? 1.0f : 0.0f, page_w_px(), m_opt.scale > 1 ? 1.0f : 0.0f, 0},
			         {occl ? 0.0f : float(base + unsigned(done)) + 0.5f, kDepthStep, 0, occl ? 1.0f : 0.0f}, {0, 0, 0, 0}};
			if (where == 2) { p.b[0] = 0; p.b[1] = 0; p.b[2] = float(base) * kDepthStep; p.b[3] = 0; }
			uint32_t dyn = write_params(p);   // (may hand the frame over and start a new one: before the instance data is placed)
			if (m_instbuf_off + size_t(n) * stride > m_inst_end) continue;
			std::memcpy(m_instbuf.map + m_instbuf_off, q + done, size_t(n) * stride);
			begin_page_pass(page, &sc);
			vkCmdBindPipeline(m_cb, VK_PIPELINE_BIND_POINT_GRAPHICS, where == 3 ? m_pipe_occ_always : occl || where == 2 ? m_pipe_occ : where == 1 ? m_pipe_quad_where : blend ? m_pipe_quad_blend : m_pipe_quad);
			vkCmdBindDescriptorSets(m_cb, VK_PIPELINE_BIND_POINT_GRAPHICS, m_pl, 0, 1, &m_set_quad, 1, &dyn);
			VkDeviceSize off = m_instbuf_off;
			vkCmdBindVertexBuffers(m_cb, 0, 1, &m_instbuf.buf, &off);
			vkCmdDraw(m_cb, 4, uint32_t(n), 0, 0);
			end_page_pass();
			m_instbuf_off += size_t(n) * stride;
			done += n;
		}
	}

	void occlude(int page, const GpuQuad *q, int count) override
	{
		CallPhase ph("occluders", page, (long long)count * (long long)sizeof(GpuQuad));
		if (count <= 0) return;
		begin_cb();
		// What a later quad hides is not shaded. The game paints back to front: the whole race scene and then, when the next
		// track opens, four black triangles over all of it; a cleared page, the masks and the logo before that; in a race
		// the far scenery and then the ground and the road over it. Every quad has its place in the drawing order as depth
		// (counted on from batch to batch, so that what comes later lies above what is on the page). First the large opaque
		// quads - no texture or one without transparent texels, not dithered - write their place into the depth buffer, for
		// the part they cover for certain. Then all quads are painted in the game's order, and a pixel passes only where no
		// such quad with a later place lies: the picture is the same, the hidden pixels are never shaded.
		// (The quads arrive here before they are drawn, all of a picture at once: the masks come last, after the scene, the
		// shadows and the cars, which are separate draw calls.)
		const int p = pidx(page);
		const unsigned base = depth_take(p, count);
		m_occ_base[p] = base;
		m_occ_left[p] = count;
		m_occ.clear();
		for (int i = 0; i < count; i++)
		{
			const uint32_t f = q[i].flags;
			if ((f & 0x2000) || ((f & 0x300) == 0x100 && (f & 0x800))) continue;   // dithered, or a texture with transparent texels
			const float *v = q[i].p;
			const float w = std::max(std::max(v[0], v[2]), std::max(v[4], v[6])) - std::min(std::min(v[0], v[2]), std::min(v[4], v[6]));
			const float h = std::max(std::max(v[1], v[3]), std::max(v[5], v[7])) - std::min(std::min(v[1], v[3]), std::min(v[5], v[7]));
			if (w * h < kOccluderArea) continue;
			m_occ.push_back(q[i]);
			m_occ.back().edge = base + unsigned(i);
		}
		if (!m_occ.empty()) quad_pass(page, m_occ.data(), int(m_occ.size()), 0, true);
	}

	void draw(int page, const GpuQuad *q, int count) override
	{
		CallPhase ph("polygons", page, (long long)count * (long long)sizeof(GpuQuad));
		if (count <= 0) return;
		begin_cb();
		// the quads' places in the order: as announced (occlude), or the next ones
		const int p = pidx(page);
		unsigned base;
		if (m_occ_left[p] >= count) { base = m_occ_base[p]; m_occ_base[p] += unsigned(count); m_occ_left[p] -= count; }
		else { m_occ_left[p] = 0; base = depth_take(p, count); }
		quad_pass(page, q, count, base, false);
	}

	void draw_over(int page, const GpuQuad *q, int count) override
	{
		// (draw() takes fresh places, later than all on the page, when none are announced)
		const int p = pidx(page);
		const int left = m_occ_left[p];
		const unsigned base = m_occ_base[p];
		m_occ_left[p] = 0;
		draw(page, q, count);
		m_occ_left[p] = left;
		m_occ_base[p] = base;
	}

	void draw_where(int page, const GpuQuad *mask, int mask_count, const GpuQuad *cover, int cover_count, const GpuQuad *q, int count) override
	{
		CallPhase ph("polygons under", page, (long long)(count + mask_count + cover_count) * (long long)sizeof(GpuQuad));
		if (count <= 0 || mask_count <= 0) return;
		begin_cb();
		// (see the OpenGL backend: the mask at the last of the places taken here, the cover at the first, the quads in
		// between and passing where the stored place is not earlier than theirs)
		const int p = pidx(page);
		m_occ_left[p] = 0;
		const unsigned base = depth_take(p, count + 3), top = base + unsigned(count) + 2;
		quad_pass(page, mask, mask_count, top, false, 2);
		if (cover_count > 0)
		{
			m_occ.assign(cover, cover + cover_count);
			for (GpuQuad &m : m_occ) m.edge = base;
			quad_pass(page, m_occ.data(), int(m_occ.size()), 0, true, 3);
		}
		quad_pass(page, q, count, base + 1, false, 1);
	}

	void draw_depth(int page, const GpuQuad *q, int count, const GpuQuad *occ, int occ_count, bool own_depth, int announced) override
	{
		CallPhase ph("depth quads", page, (long long)(count + occ_count) * (long long)sizeof(GpuQuad));
		if (count <= 0) return;
		const size_t stride = sizeof(GpuQuad);
		if (size_t(count + occ_count) * stride > INST_BYTES / 2) { draw(page, q, count); return; }   // (no object has that many quads)
		// (quads that were announced, see occlude: their places in the order are passed over)
		if (const int p = pidx(page); announced > 0 && m_occ_left[p] >= announced) { m_occ_base[p] += unsigned(announced); m_occ_left[p] -= announced; }
		begin_cb();
		// (see the OpenGL backend: the depth buffer is emptied in the object's rectangle, used for its own depth, emptied again)
		const bool crop = m_page_cropped[pidx(page)];
		const int cx = crop ? (m_opt.wide_margin - kCropSlack) * m_opt.scale : 0;
		const int ch = std::min(512, m_vis_rows + kCropSlack) * m_opt.scale;
		const VkRect2D sc{{cx, 0}, {uint32_t(page_w() - 2 * cx), uint32_t(ch)}};
		float minx = 1e9f, miny = 1e9f, maxx = -1e9f, maxy = -1e9f;
		for (int i = 0; i < count; i++)
			for (int k = 0; k < 4; k++)
			{
				minx = std::min(minx, q[i].p[k * 2]); maxx = std::max(maxx, q[i].p[k * 2]);
				miny = std::min(miny, q[i].p[k * 2 + 1]); maxy = std::max(maxy, q[i].p[k * 2 + 1]);
			}
		const int x0 = std::max(cx, int(std::floor(minx - 2)) * m_opt.scale), x1 = std::min(page_w() - cx, int(std::ceil(maxx + 2)) * m_opt.scale);
		const int y0 = std::max(0, int(std::floor(miny - 2)) * m_opt.scale), y1 = std::min(ch, int(std::ceil(maxy + 2)) * m_opt.scale);
		if (x1 <= x0 || y1 <= y0) return;
		for (;;)
		{
			const size_t total = size_t(count + occ_count);
			if ((m_inst_end - m_instbuf_off) / stride < total) { CallPhase full("inst-full"); submit_wait(); begin_cb(); continue; }
			Params p{{m_opt.filter_textures ? 1.0f : 0.0f, page_w_px(), m_opt.scale > 1 ? 1.0f : 0.0f, 0}, {0, 1.0f, 0, 2.0f}, {0, 0, 0, 0}};
			uint32_t dyn = write_params(p);   // (may hand the frame over and start a new one: before the instance data is placed)
			if (m_instbuf_off + total * stride > m_inst_end) continue;
			// (the occluders first, then the object's quads)
			if (occ_count > 0) std::memcpy(m_instbuf.map + m_instbuf_off, occ, size_t(occ_count) * stride);
			std::memcpy(m_instbuf.map + m_instbuf_off + size_t(occ_count) * stride, q, size_t(count) * stride);
			begin_page_pass(page, &sc);
			VkClearAttachment ca{VK_IMAGE_ASPECT_DEPTH_BIT, 0, {}};
			ca.clearValue.depthStencil = {0.0f, 0};
			VkClearRect r{{{x0, y0}, {uint32_t(x1 - x0), uint32_t(y1 - y0)}}, 0, 1};
			vkCmdClearAttachments(m_cb, 1, &ca, 1, &r);
			VkDeviceSize off = m_instbuf_off;
			// (nothing outside the object's rectangle: the occluders are large, and beyond it the depth buffer holds the
			// places in the drawing order - written there, their depth kept later polygons from being painted)
			const VkRect2D own{{x0, y0}, {uint32_t(x1 - x0), uint32_t(y1 - y0)}};
			vkCmdSetScissor(m_cb, 0, 1, &own);
			if (occ_count > 0)
			{
				// (see the OpenGL backend: what lies in front of the object writes its depth and nothing else)
				vkCmdBindPipeline(m_cb, VK_PIPELINE_BIND_POINT_GRAPHICS, m_pipe_quad_late_occ);
				vkCmdBindDescriptorSets(m_cb, VK_PIPELINE_BIND_POINT_GRAPHICS, m_pl, 0, 1, &m_set_quad, 1, &dyn);
				vkCmdBindVertexBuffers(m_cb, 0, 1, &m_instbuf.buf, &off);
				vkCmdDraw(m_cb, 4, uint32_t(occ_count), 0, 0);
				off += size_t(occ_count) * stride;
			}
			vkCmdBindPipeline(m_cb, VK_PIPELINE_BIND_POINT_GRAPHICS, own_depth ? m_pipe_quad_late : m_pipe_quad_late_order);
			vkCmdBindDescriptorSets(m_cb, VK_PIPELINE_BIND_POINT_GRAPHICS, m_pl, 0, 1, &m_set_quad, 1, &dyn);
			vkCmdBindVertexBuffers(m_cb, 0, 1, &m_instbuf.buf, &off);
			vkCmdDraw(m_cb, 4, uint32_t(count), 0, 0);
			vkCmdClearAttachments(m_cb, 1, &ca, 1, &r);
			end_page_pass();
			m_instbuf_off += total * stride;
			break;
		}
	}

	void draw_shadows(int page, const GpuQuad *q, int count) override
	{
		CallPhase ph("shadows", page, (long long)count * (long long)sizeof(GpuQuad));
		if (count <= 0 || shadows_empty(q, count)) return;
		begin_cb();
		// An announced batch (shadows_ahead): its masks are made together with those of the batches after it, and here it
		// only darkens the page. What follows below is a batch alone - one not announced, or one no layer was free for.
		if (const int at = m_splan.find(q, count); at >= 0)
		{
			ShadowPlan::Batch &a = m_splan.b[size_t(at)];
			if (!a.live) return;
			if (a.layer < 0) shadow_round(at);
			a.live = false;
			if (a.layer >= 0)
			{
				Params pc{{-1, -1, 1, 1}, {0, 0, 1, 1}, {m_opt.shadow_strength, 0, 0, 0}};
				uint32_t dyn2 = write_params(pc);
				const VkRect2D rp{{a.rp[0], a.rp[1]}, {uint32_t(a.rp[2] - a.rp[0]), uint32_t(a.rp[3] - a.rp[1])}};
				begin_page_pass(page);
				vkCmdSetScissor(m_cb, 0, 1, &rp);
				vkCmdBindPipeline(m_cb, VK_PIPELINE_BIND_POINT_GRAPHICS, m_pipe_scomp);
				vkCmdBindDescriptorSets(m_cb, VK_PIPELINE_BIND_POINT_GRAPHICS, m_pl, 0, 1, &m_set_maskl[a.layer][1], 1, &dyn2);
				vkCmdDraw(m_cb, 4, 1, 0, 0);
				end_page_pass();
				return;
			}
		}
		// Soft shadows in three small steps instead of one large one. Before, every pixel of the batch's rectangle on the page
		// read the mask 49 times: at 6x and with a few cars near the camera that alone took longer than a display refresh
		// (15-20 ms on the GPU, the cause of the hitches in traffic). Now the mask is drawn at no more than twice the arcade
		// resolution (a soft shadow has no finer detail), blurred there into a second mask, and the page reads that one once
		// per pixel. Each step only touches the batch's rectangle; the first reaches a radius further than the second, so
		// that the blur never reads what an earlier shadow left in the mask.
		const int sz = page_h(), pw = page_w();
		const int ms = mask_scale(m_opt), mw = mask_w(), mh = mask_h();
		const float sc = float(m_opt.scale), radius = std::max(0.5f, m_opt.shadow_soft);   // in arcade pixels
		float minx = 1e9f, miny = 1e9f, maxx = -1e9f, maxy = -1e9f;
		for (int i = 0; i < count; i++)
			for (int k = 0; k < 4; k++)
			{
				minx = std::min(minx, q[i].p[k * 2]); maxx = std::max(maxx, q[i].p[k * 2]);
				miny = std::min(miny, q[i].p[k * 2 + 1]); maxy = std::max(maxy, q[i].p[k * 2 + 1]);
			}
		// the batch's rectangle in arcade pixels, grown by `g` radii, in pixels of a target that is `k` times the arcade size
		auto rect = [&](float g, float k, int w, int h, VkRect2D &r) {
			const int x0 = std::clamp(int(std::floor((minx - radius * g - 1) * k)), 0, w), x1 = std::clamp(int(std::ceil((maxx + radius * g + 1) * k)), 0, w);
			const int y0 = std::clamp(int(std::floor((miny - radius * g - 1) * k)), 0, h), y1 = std::clamp(int(std::ceil((maxy + radius * g + 1) * k)), 0, h);
			r = {{x0, y0}, {uint32_t(std::max(0, x1 - x0)), uint32_t(std::max(0, y1 - y0))}};
			return x1 > x0 && y1 > y0;
		};
		VkRect2D rm, rb, rp;
		if (!rect(2, float(ms), mw, mh, rm) || !rect(1, float(ms), mw, mh, rb) || !rect(1, sc, pw, sz, rp)) return;
		// The page's rectangle stays inside what the blur writes: rounded for itself it could reach a pixel further, and that
		// pixel read what an earlier shadow had left in the second mask (a faint line at the rectangle's edge; with the
		// pictures in between the earlier shadow is the same car's, half a step away).
		{
			const int b0[4] = {rb.offset.x, rb.offset.y, rb.offset.x + int(rb.extent.width), rb.offset.y + int(rb.extent.height)}, lim[4] = {0, 0, mw, mh};
			int r[4] = {rp.offset.x, rp.offset.y, rp.offset.x + int(rp.extent.width), rp.offset.y + int(rp.extent.height)};
			for (int k = 0; k < 2; k++)
			{
				if (b0[k] > lim[k]) r[k] = std::max(r[k], int(std::ceil((float(b0[k]) + 0.5f) * sc / float(ms) - 0.5f)));
				if (b0[k + 2] < lim[k + 2]) r[k + 2] = std::min(r[k + 2], int(std::floor((float(b0[k + 2]) - 0.5f) * sc / float(ms) - 0.5f)) + 1);
			}
			if (r[2] <= r[0] || r[3] <= r[1]) return;
			rp = {{r[0], r[1]}, {uint32_t(r[2] - r[0]), uint32_t(r[3] - r[1])}};
		}
		const VkViewport mvp{0, 0, float(mw), float(mh), 0, 1};

		const size_t stride = sizeof(GpuQuad);
		for (int done = 0; done < count;)
		{
			// 1. hard coverage into the mask (the render pass clears its area)
			size_t room = (m_inst_end - m_instbuf_off) / stride;
			if (room < 256) { CallPhase full("inst-full"); submit_wait(); begin_cb(); continue; }
			int n = int(std::min<size_t>(size_t(count - done), room));
			std::memcpy(m_instbuf.map + m_instbuf_off, q + done, size_t(n) * stride);

			Params pm{{0, page_w_px(), 0, 0}, {0, 0, 0, 0}, {0, 0, 0, 0}};
			uint32_t dyn = write_params(pm);
			VkClearValue clear{};
			{
				VkRenderPassBeginInfo rbi{VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO};
				rbi.renderPass = m_rp_mask; rbi.framebuffer = m_mask_fb;
				rbi.renderArea = rm;
				rbi.clearValueCount = 1; rbi.pClearValues = &clear;
				vkCmdBeginRenderPass(m_cb, &rbi, VK_SUBPASS_CONTENTS_INLINE);
				vkCmdSetViewport(m_cb, 0, 1, &mvp);
				vkCmdSetScissor(m_cb, 0, 1, &rm);
				vkCmdBindPipeline(m_cb, VK_PIPELINE_BIND_POINT_GRAPHICS, m_pipe_smask);
				vkCmdBindDescriptorSets(m_cb, VK_PIPELINE_BIND_POINT_GRAPHICS, m_pl, 0, 1, &m_set_quad, 1, &dyn);
				VkDeviceSize off = m_instbuf_off;
				vkCmdBindVertexBuffers(m_cb, 0, 1, &m_instbuf.buf, &off);
				vkCmdDraw(m_cb, 4, uint32_t(n), 0, 0);
				vkCmdEndRenderPass(m_cb);
			}
			m_instbuf_off += size_t(n) * stride;
			done += n;

			// 2. blurred into the second mask
			{
				Params pb{{-1, -1, 1, 1}, {0, 0, 1, 1}, {0, radius * float(ms), 1.0f / float(mw), 1.0f / float(mh)}};
				uint32_t dynb = write_params(pb);
				VkRenderPassBeginInfo rbi{VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO};
				rbi.renderPass = m_rp_mask; rbi.framebuffer = m_mask2_fb;
				rbi.renderArea = rb;
				rbi.clearValueCount = 1; rbi.pClearValues = &clear;
				vkCmdBeginRenderPass(m_cb, &rbi, VK_SUBPASS_CONTENTS_INLINE);
				vkCmdSetViewport(m_cb, 0, 1, &mvp);
				vkCmdSetScissor(m_cb, 0, 1, &rb);
				vkCmdBindPipeline(m_cb, VK_PIPELINE_BIND_POINT_GRAPHICS, m_pipe_sblur);
				vkCmdBindDescriptorSets(m_cb, VK_PIPELINE_BIND_POINT_GRAPHICS, m_pl, 0, 1, &m_set_shadow, 1, &dynb);
				vkCmdDraw(m_cb, 4, 1, 0, 0);
				vkCmdEndRenderPass(m_cb);
			}

			// 3. the blurred mask darkens the page
			Params pc{{-1, -1, 1, 1}, {0, 0, 1, 1}, {m_opt.shadow_strength, 0, 0, 0}};
			uint32_t dyn2 = write_params(pc);
			begin_page_pass(page);
			vkCmdSetScissor(m_cb, 0, 1, &rp);
			vkCmdBindPipeline(m_cb, VK_PIPELINE_BIND_POINT_GRAPHICS, m_pipe_scomp);
			vkCmdBindDescriptorSets(m_cb, VK_PIPELINE_BIND_POINT_GRAPHICS, m_pl, 0, 1, &m_set_shadow2, 1, &dyn2);
			vkCmdDraw(m_cb, 4, 1, 0, 0);
			end_page_pass();
		}
	}

	void shadows_ahead(int page, const GpuQuad *quads, const std::pair<int, int> *runs, int n) override
	{
		(void)page;
		m_splan.set(quads, runs, n, std::max(0.5f, m_opt.shadow_soft), mask_scale(m_opt), mask_w(), mask_h(), float(m_opt.scale), page_w(), page_h());
	}

	// The masks of batch `first` and of the later announced batches that find a layer (ShadowPlan): a layer's mask takes
	// the quads of all its batches in one render pass, then each of them is blurred into the layer's second mask in
	// another - the same two steps as for a batch alone, see draw_shadows.
	void shadow_round(int first)
	{
		const size_t stride = sizeof(GpuQuad);
		const int layers = mask_scale(m_opt) <= 2 ? kShadowLayers : 0;
		if ((m_inst_end - m_instbuf_off) / stride < 4096) { CallPhase full("inst-full"); submit_wait(); begin_cb(); }
		m_splan.round(first, layers, (m_inst_end - m_instbuf_off) / stride, m_spick);
		if (m_spick.empty()) return;
		const int ms = mask_scale(m_opt), mw = mask_w(), mh = mask_h();
		const float radius = std::max(0.5f, m_opt.shadow_soft);
		const VkViewport mvp{0, 0, float(mw), float(mh), 0, 1};
		Params pm{{0, page_w_px(), 0, 0}, {0, 0, 0, 0}, {0, 0, 0, 0}};
		const uint32_t dyn = write_params(pm);
		Params pb{{-1, -1, 1, 1}, {0, 0, 1, 1}, {0, radius * float(ms), 1.0f / float(mw), 1.0f / float(mh)}};
		const uint32_t dynb = write_params(pb);
		VkClearValue clear{};
		for (int l = 0; l < layers; l++)
		{
			// (the layer's quads, and the rectangle its mask is cleared in: all of its batches' `rm`)
			const VkDeviceSize off = m_instbuf_off;
			uint32_t n = 0;
			int u[4] = {0, 0, 0, 0};
			for (int i : m_spick)
			{
				const ShadowPlan::Batch &a = m_splan.b[size_t(i)];
				if (a.layer != l) continue;
				if (!n) for (int k = 0; k < 4; k++) u[k] = a.rm[k];
				else { u[0] = std::min(u[0], a.rm[0]); u[1] = std::min(u[1], a.rm[1]); u[2] = std::max(u[2], a.rm[2]); u[3] = std::max(u[3], a.rm[3]); }
				std::memcpy(m_instbuf.map + m_instbuf_off, a.q, size_t(a.count) * stride);
				m_instbuf_off += size_t(a.count) * stride;
				n += uint32_t(a.count);
			}
			if (!n) continue;
			const VkRect2D ur{{u[0], u[1]}, {uint32_t(u[2] - u[0]), uint32_t(u[3] - u[1])}};
			VkRenderPassBeginInfo rbi{VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO};
			rbi.renderPass = m_rp_mask; rbi.framebuffer = m_maskl_fb[l][0];
			rbi.renderArea = ur;
			rbi.clearValueCount = 1; rbi.pClearValues = &clear;
			vkCmdBeginRenderPass(m_cb, &rbi, VK_SUBPASS_CONTENTS_INLINE);
			vkCmdSetViewport(m_cb, 0, 1, &mvp);
			vkCmdSetScissor(m_cb, 0, 1, &ur);
			vkCmdBindPipeline(m_cb, VK_PIPELINE_BIND_POINT_GRAPHICS, m_pipe_smask);
			vkCmdBindDescriptorSets(m_cb, VK_PIPELINE_BIND_POINT_GRAPHICS, m_pl, 0, 1, &m_set_quad, 1, &dyn);
			vkCmdBindVertexBuffers(m_cb, 0, 1, &m_instbuf.buf, &off);
			vkCmdDraw(m_cb, 4, n, 0, 0);
			vkCmdEndRenderPass(m_cb);

			// (this pass keeps what the second mask holds: the batches prepared earlier and not on the page yet)
			const VkRect2D all{{0, 0}, {uint32_t(mw), uint32_t(mh)}};
			rbi.renderPass = m_rp_maskl; rbi.framebuffer = m_maskl_fb[l][1];
			rbi.renderArea = all;
			rbi.clearValueCount = 0; rbi.pClearValues = nullptr;
			vkCmdBeginRenderPass(m_cb, &rbi, VK_SUBPASS_CONTENTS_INLINE);
			vkCmdSetViewport(m_cb, 0, 1, &mvp);
			vkCmdBindPipeline(m_cb, VK_PIPELINE_BIND_POINT_GRAPHICS, m_pipe_sblur);
			vkCmdBindDescriptorSets(m_cb, VK_PIPELINE_BIND_POINT_GRAPHICS, m_pl, 0, 1, &m_set_maskl[l][0], 1, &dynb);
			for (int i : m_spick)
			{
				const ShadowPlan::Batch &a = m_splan.b[size_t(i)];
				if (a.layer != l) continue;
				const VkRect2D rb{{a.rb[0], a.rb[1]}, {uint32_t(a.rb[2] - a.rb[0]), uint32_t(a.rb[3] - a.rb[1])}};
				vkCmdSetScissor(m_cb, 0, 1, &rb);
				vkCmdDraw(m_cb, 4, 1, 0, 0);
			}
			vkCmdEndRenderPass(m_cb);
		}
	}

	void latch(int page, int visible_rows) override
	{
		CallPhase ph("latch", page);
		begin_cb();
		m_vis_rows = std::clamp(visible_rows, 1, 512);
		int sz = m_vis_rows * m_opt.scale, pw = page_w();
		// a page whose margins were not drawn (see quad_pass) is shown as 4:3; it is copied whole all the same: a copy of a part
		// of the image, with an offset, took 3.5 ms at 8x where the whole takes 0.3 (measured on an RTX 3060: not the fast path)
		m_disp_cropped = m_page_cropped[pidx(page)];
		const int cx = 0;
		Img &src = m_page[pidx(page)];
		barrier(src.img, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
		        VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT | VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT,
		        VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT, VK_ACCESS_TRANSFER_READ_BIT);
		barrier(m_disp.img, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
		        VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_ACCESS_SHADER_READ_BIT, VK_ACCESS_TRANSFER_WRITE_BIT);
		VkImageCopy c{};
		c.srcSubresource = c.dstSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
		c.srcOffset = c.dstOffset = {cx, 0, 0};
		c.extent = {uint32_t(pw - 2 * cx), uint32_t(sz), 1};
		vkCmdCopyImage(m_cb, src.img, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, m_disp.img, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &c);
		barrier(m_disp.img, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
		        VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, VK_ACCESS_TRANSFER_WRITE_BIT, VK_ACCESS_SHADER_READ_BIT);
		barrier(src.img, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
		        VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT | VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,
		        VK_ACCESS_TRANSFER_READ_BIT, VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT);
	}

	void copy_page(int from, int to) override
	{
		if (pages() < 3 && (from > 1 || to > 1)) return;
		CallPhase ph("copy page", to);
		begin_cb();
		m_page_cropped[pidx(to)] = m_page_cropped[pidx(from)];
		Img &src = m_page[pidx(from)], &dst = m_page[pidx(to)];
		const VkPipelineStageFlags use = VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT | VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
		const VkAccessFlags used = VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
		barrier(src.img, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, use, VK_PIPELINE_STAGE_TRANSFER_BIT, used, VK_ACCESS_TRANSFER_READ_BIT);
		barrier(dst.img, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, use, VK_PIPELINE_STAGE_TRANSFER_BIT, used, VK_ACCESS_TRANSFER_WRITE_BIT);
		VkImageCopy c{};
		c.srcSubresource = c.dstSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
		c.extent = {uint32_t(page_w()), uint32_t(page_h()), 1};
		vkCmdCopyImage(m_cb, src.img, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, dst.img, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &c);
		barrier(dst.img, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_PIPELINE_STAGE_TRANSFER_BIT, use, VK_ACCESS_TRANSFER_WRITE_BIT, used);
		barrier(src.img, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_PIPELINE_STAGE_TRANSFER_BIT, use, VK_ACCESS_TRANSFER_READ_BIT, used);
	}

	void restore_overlay(const uint16_t *layer) override
	{
		CallPhase ph("overlay", 0, 512 * 1024);
		copy_rows_to_image(m_tex_ovl, layer, 512 * 2, 512, 0, 512);
	}

	void present(int vis_w, int vis_h) override
	{
		CallPhase ph("present");
		const int page = 0;
		m_last_vis_w = vis_w; m_last_vis_h = vis_h;
		if (m_sc_dirty) { std::string e; vkDeviceWaitIdle(m_dev); create_swapchain(e); }
		if (!m_sc) { submit_wait(); return; }
		begin_cb();
		// The frame before this one is finished before this one is handed over. Without that the wait came at the first upload
		// of the frame after next (the slot's fence), in the middle of the emulated frame, and with two pictures queued on a
		// FIFO swapchain the driver released that fence in bursts: nothing for seven frames, then 40 to 60 ms (measured: 333
		// such waits in one race, docs/PERFORMANCE.md). Here the wait is the frame's pace: it ends with the display's vblank,
		// once per frame, in the present; the GPU still renders a frame while the CPU emulates the next one.
		// (set_debug 16 = the old behaviour, for comparison.)
		if (!(m_debug & 16)) { CallPhase w("wait-prev"); wait_slot(m_slot ^ 1); }   // (the same limit as VideoOptions::frame_ahead_limit in OpenGL, always on here)

		uint32_t idx = 0;
		VkResult r = vkAcquireNextImageKHR(m_dev, m_sc, UINT64_MAX, m_sem_acq, VK_NULL_HANDLE, &idx);
		if (r == VK_ERROR_OUT_OF_DATE_KHR) { m_sc_dirty = true; submit_wait(); return; }
		if (r != VK_SUCCESS && r != VK_SUBOPTIMAL_KHR) { submit_wait(); return; }

		// letterbox rect
		float dw = float(m_sc_ext.width), dh = float(m_sc_ext.height);
		float tw = dw, th = dh;
		const bool pillar = (m_pillar || m_disp_cropped) && m_opt.wide_margin > 0 && m_opt.keep_aspect;
		if (m_opt.keep_aspect)
		{
			float a = pillar ? 4.0f / 3.0f : m_opt.aspect;
			if (dw / dh > a) { th = dh; tw = dh * a; } else { tw = dw; th = dw / a; }
			if (m_opt.integer_scale)
			{
				float k = std::max(1.0f, std::floor(th / float(vis_h)));
				th = k * vis_h; tw = th * a;
				if (tw > dw) { tw = dw; th = tw / a; }
			}
		}
		float x0 = (dw - tw) * 0.5f, y0 = (dh - th) * 0.5f;
		Params p{{x0 / dw * 2 - 1, y0 / dh * 2 - 1, (x0 + tw) / dw * 2 - 1, (y0 + th) / dh * 2 - 1},
		         {pillar ? float(m_opt.wide_margin) / page_w_px() : 0.0f, 0, float(vis_w + (pillar ? 1 : 2) * m_opt.wide_margin) / page_w_px(), float(vis_h) / 512.0f}, {0, float(m_opt.look), m_opt.look_strength, 0}};
		uint32_t dyn = write_params(p);
		// the bezel: its screen on the rectangle of the picture's shape (the 4:3 picture of a menu lies inside it), drawn first
		// with the present pass as it is (look 0). (Its parameters before the render pass: write_params may hand the frame over.)
		uint32_t dyn_bezel = 0;
		const bool bezel = m_bezel_img.img && m_opt.keep_aspect;
		if (bezel)
		{
			float bw = dw, bh = dh, r[4];
			const float a = m_opt.aspect;
			if (dw / dh > a) { bh = dh; bw = dh * a; } else { bw = dw; bh = dw / a; }
			if (m_opt.integer_scale) { bh = th; bw = bh * a; }
			bezel_place(m_bezel, (dw - bw) * 0.5f, (dh - bh) * 0.5f, bw, bh, r);
			dyn_bezel = write_params(Params{{r[0] / dw * 2 - 1, r[1] / dh * 2 - 1, r[2] / dw * 2 - 1, r[3] / dh * 2 - 1}, {0, 0, 1, 1}, {0, 0, 0, 0}});
		}
		// the options menu over it all (its parameters too before the render pass)
		uint32_t dyn_menu = 0;
		const bool menu = !m_menu_cmds.empty() && m_pipe_menu != VK_NULL_HANDLE;
		if (menu) dyn_menu = write_params(Params{{2.0f / m_menu_w, 2.0f / m_menu_h, -1.0f, -1.0f}, {0, 0, 0, 0}, {0, 0, 0, 0}});
		const bool menu_drawn = menu && menu_buffers();

		VkClearValue clear{};
		VkRenderPassBeginInfo rb{VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO};
		rb.renderPass = m_rp_swap;
		rb.framebuffer = m_sc_fb[idx];
		rb.renderArea = {{0, 0}, m_sc_ext};
		rb.clearValueCount = 1; rb.pClearValues = &clear;
		vkCmdBeginRenderPass(m_cb, &rb, VK_SUBPASS_CONTENTS_INLINE);
		VkViewport vp{0, 0, dw, dh, 0, 1};
		VkRect2D sc{{0, 0}, m_sc_ext};
		vkCmdSetViewport(m_cb, 0, 1, &vp);
		vkCmdSetScissor(m_cb, 0, 1, &sc);
		vkCmdBindPipeline(m_cb, VK_PIPELINE_BIND_POINT_GRAPHICS, m_pipe_present);
		if (bezel)
		{
			vkCmdBindDescriptorSets(m_cb, VK_PIPELINE_BIND_POINT_GRAPHICS, m_pl, 0, 1, &m_set_bezel, 1, &dyn_bezel);
			vkCmdDraw(m_cb, 4, 1, 0, 0);
		}
		vkCmdBindDescriptorSets(m_cb, VK_PIPELINE_BIND_POINT_GRAPHICS, m_pl, 0, 1, &m_set_present[page], 1, &dyn);
		vkCmdDraw(m_cb, 4, 1, 0, 0);
		if (menu_drawn)
		{
			vkCmdBindPipeline(m_cb, VK_PIPELINE_BIND_POINT_GRAPHICS, m_pipe_menu);
			VkDeviceSize zero = 0;
			vkCmdBindVertexBuffers(m_cb, 0, 1, &m_menu_vb[m_slot].buf, &zero);
			vkCmdBindIndexBuffer(m_cb, m_menu_ib[m_slot].buf, 0, VK_INDEX_TYPE_UINT16);
			const float kx = dw / m_menu_w, ky = dh / m_menu_h;
			for (const MenuCmd &c : m_menu_cmds)
			{
				if (c.index_count == 0 || c.texture == 0 || c.texture > m_menu_tex.size() || !m_menu_tex[c.texture - 1].img.img) continue;
				const float cx0 = std::clamp(c.clip[0] * kx, 0.0f, dw), cy0 = std::clamp(c.clip[1] * ky, 0.0f, dh);
				const float cx1 = std::clamp(c.clip[2] * kx, 0.0f, dw), cy1 = std::clamp(c.clip[3] * ky, 0.0f, dh);
				if (cx1 <= cx0 || cy1 <= cy0) continue;
				VkRect2D cut{{int32_t(cx0), int32_t(cy0)}, {uint32_t(cx1 - cx0), uint32_t(cy1 - cy0)}};
				vkCmdSetScissor(m_cb, 0, 1, &cut);
				vkCmdBindDescriptorSets(m_cb, VK_PIPELINE_BIND_POINT_GRAPHICS, m_pl, 0, 1, &m_menu_tex[c.texture - 1].set, 1, &dyn_menu);
				vkCmdDrawIndexed(m_cb, c.index_count, 1, c.first_index, int32_t(c.vertex_base), 0);
			}
		}
		vkCmdEndRenderPass(m_cb);
		// (read_window: this picture into host memory)
		Buf grab;
		if (m_grab && m_sc_readable)
		{
			std::string err;
			if (make_buffer(grab, size_t(m_sc_ext.width) * m_sc_ext.height * 4, VK_BUFFER_USAGE_TRANSFER_DST_BIT, true, err))
			{
				barrier(m_sc_img[idx], VK_IMAGE_LAYOUT_PRESENT_SRC_KHR, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,
				        VK_PIPELINE_STAGE_TRANSFER_BIT, VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT, VK_ACCESS_TRANSFER_READ_BIT);
				VkBufferImageCopy c{};
				c.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
				c.imageExtent = {m_sc_ext.width, m_sc_ext.height, 1};
				vkCmdCopyImageToBuffer(m_cb, m_sc_img[idx], VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, grab.buf, 1, &c);
				barrier(m_sc_img[idx], VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, VK_IMAGE_LAYOUT_PRESENT_SRC_KHR, VK_PIPELINE_STAGE_TRANSFER_BIT,
				        VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, VK_ACCESS_TRANSFER_READ_BIT, 0);
			}
			else destroy_buf(grab);
		}
		if (m_qpool) { vkCmdWriteTimestamp(m_cb, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, m_qpool, uint32_t(m_slot) * 2 + 1); m_ts_valid[m_slot] = true; }
		vkEndCommandBuffer(m_cb);

		VkPipelineStageFlags wait = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
		VkSubmitInfo sub{VK_STRUCTURE_TYPE_SUBMIT_INFO};
		sub.waitSemaphoreCount = 1; sub.pWaitSemaphores = &m_sem_acq; sub.pWaitDstStageMask = &wait;
		sub.commandBufferCount = 1; sub.pCommandBuffers = &m_cb;
		sub.signalSemaphoreCount = 1; sub.pSignalSemaphores = &m_sem_rel_img[idx];
		vkQueueSubmit(m_q, 1, &sub, m_fence);
		if (grab.buf)
		{
			// (the fence stays set: wait_slot takes it as the frame's end, as always)
			vkWaitForFences(m_dev, 1, &m_fence, VK_TRUE, UINT64_MAX);
			m_grab_w = int(m_sc_ext.width); m_grab_h = int(m_sc_ext.height);
			m_grab_px.resize(size_t(m_grab_w) * m_grab_h);
			std::memcpy(m_grab_px.data(), grab.map, m_grab_px.size() * 4);
			const bool bgr = m_sc_fmt.format == VK_FORMAT_B8G8R8A8_UNORM || m_sc_fmt.format == VK_FORMAT_B8G8R8A8_SRGB;
			for (uint32_t &c : m_grab_px) c = 0xff000000u | (bgr ? (c & 0xff00u) | ((c & 0xffu) << 16) | ((c >> 16) & 0xffu) : c & 0xffffffu);
			destroy_buf(grab);
		}

		VkPresentInfoKHR pi{VK_STRUCTURE_TYPE_PRESENT_INFO_KHR};
		pi.waitSemaphoreCount = 1; pi.pWaitSemaphores = &m_sem_rel_img[idx];
		pi.swapchainCount = 1; pi.pSwapchains = &m_sc; pi.pImageIndices = &idx;
		// Paced by the display (set_pace_by_display): every present carries a number, and the one before it is waited for
		// until it is on the display. The FIFO swapchain otherwise takes up to three pictures, and the loop ran into a full
		// queue every other frame: California Speed's frames came 10 and 22 ms apart in turn (18 Dec 2026).
		const bool pace = m_pace_display && m_has_present_wait && m_sc_fifo;
		VkPresentIdKHR pid{VK_STRUCTURE_TYPE_PRESENT_ID_KHR};
		const uint64_t present_id = ++m_present_id;
		if (pace) { pid.swapchainCount = 1; pid.pPresentIds = &present_id; pi.pNext = &pid; }
		VkResult pr = vkQueuePresentKHR(m_q, &pi);
		if (pr == VK_ERROR_OUT_OF_DATE_KHR || pr == VK_SUBOPTIMAL_KHR) m_sc_dirty = true;
		if (pace && m_last_paced_id + 1 == present_id && present_id > 1 && !m_sc_dirty)
		{
			CallPhase w("wait-shown");
			if (vkWaitForPresentKHR(m_dev, m_sc, present_id - 1, 100000000ull) == VK_SUCCESS)
			{
				LARGE_INTEGER q, f; QueryPerformanceCounter(&q); QueryPerformanceFrequency(&f);
				m_shown = double(q.QuadPart) / double(f.QuadPart);
			}
		}
		m_last_paced_id = pace ? present_id : 0;

		m_recording = false;
		m_inflight[m_slot] = true;
		select_slot(m_slot ^ 1);
		g_calltrace.frame++;
	}

	double last_gpu_ms() const override { return m_gpu_ms; }
	void set_debug(int flags) override { m_debug = flags; }
	bool set_pace_by_display(bool on) override { m_pace_display = on && m_has_present_wait; return m_pace_display; }
	double last_shown() const override { return m_pace_display ? m_shown : 0.0; }
	double m_wake_best = 0;      // (wake_gpu: the shortest portion so far, and whether a pause has measured it)
	bool m_wake_known = false;
	void wake_gpu() override
	{
		Buf b;
		std::string err;
		if (!make_buffer(b, size_t(64) << 20, VK_BUFFER_USAGE_TRANSFER_DST_BIT, false, err)) { destroy_buf(b); return; }
		LARGE_INTEGER q, f; QueryPerformanceFrequency(&f);
		auto ms = [&] { QueryPerformanceCounter(&q); return double(q.QuadPart) * 1000.0 / double(f.QuadPart); };
		// (portions of a few milliseconds, some 20 at the lowest clocks. Awake: five in a row near the best this card has
		// shown, here or at a pause before; 300 ms at the most)
		const double t0 = ms();
		double first = 0;
		for (int awake = 0; awake < 5;)
		{
			const double t = ms();
			begin_cb();
			for (int i = 0; i < 8; i++) vkCmdFillBuffer(m_cb, b.buf, 0, VK_WHOLE_SIZE, uint32_t(i));
			submit_wait();
			const double now = ms(), took = now - t;
			if (first == 0) first = took;
			if (m_wake_best == 0 || took < m_wake_best) m_wake_best = took;
			awake = took < m_wake_best * 1.4 && (m_wake_known || took < first * 0.4) ? awake + 1 : 0;
			if (now - t0 > 300.0) break;
		}
		m_wake_known = true;
		destroy_buf(b);
	}
	bool m_has_present_wait = false, m_pace_display = false, m_sc_fifo = false;
	uint64_t m_present_id = 0, m_last_paced_id = 0;
	double m_shown = 0.0;
	int m_debug = 0;

	bool read_display(std::vector<uint32_t> &out, int &w, int &h) override
	{
		CallPhase ph("readback");
		Img &rp = m_disp;
		w = page_w(); h = page_h();
		size_t bytes = size_t(w) * h * 4;
		Buf rb;
		std::string err;
		if (!make_buffer(rb, bytes, VK_BUFFER_USAGE_TRANSFER_DST_BIT, true, err)) return false;
		begin_cb();
		barrier(rp.img, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
		        VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_ACCESS_SHADER_READ_BIT, VK_ACCESS_TRANSFER_READ_BIT);
		VkBufferImageCopy c{};
		c.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
		c.imageExtent = {uint32_t(w), uint32_t(h), 1};
		vkCmdCopyImageToBuffer(m_cb, rp.img, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, rb.buf, 1, &c);
		barrier(rp.img, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
		        VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, VK_ACCESS_TRANSFER_READ_BIT, VK_ACCESS_SHADER_READ_BIT);
		submit_wait();
		out.resize(size_t(w) * h);
		std::memcpy(out.data(), rb.map, bytes);
		destroy_buf(rb);
		return true;
	}

private:
	int m_ovl_off[3] = {0, 0, 0};
	// resolution of the shadow masks, as a multiple of the arcade's: a soft shadow needs no more than twice, a hard one the page's
	static int mask_scale(const VideoOptions &o) { const int sc = std::clamp(o.scale, 1, 16); return o.shadow_soft >= 1.0f ? std::min(sc, 2) : sc; }
	int mask_w() const { return (m_opt.page_cols + 2 * m_opt.wide_margin) * mask_scale(m_opt); }
	int mask_h() const { return 512 * mask_scale(m_opt); }
	int page_w() const { return (m_opt.page_cols + 2 * m_opt.wide_margin) * m_opt.scale; }
	int page_h() const { return 512 * m_opt.scale; }
	float page_w_px() const { return float(m_opt.page_cols + 2 * m_opt.wide_margin); }
	static constexpr size_t INST_BYTES = 16u << 20, STAGE_BYTES = 32u << 20, UBO_BYTES = 1u << 20;

	// ---- memory helpers ---------------------------------------------------------------------------
	uint32_t find_mem(uint32_t bits, VkMemoryPropertyFlags want) const
	{
		for (uint32_t i = 0; i < m_memprops.memoryTypeCount; i++)
			if ((bits & (1u << i)) && (m_memprops.memoryTypes[i].propertyFlags & want) == want)
				return i;
		return ~0u;
	}

	bool make_buffer(Buf &b, size_t size, VkBufferUsageFlags usage, bool host, std::string &err)
	{
		VkBufferCreateInfo bi{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
		bi.size = size; bi.usage = usage; bi.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
		VKCHECK(vkCreateBuffer(m_dev, &bi, nullptr, &b.buf), "vkCreateBuffer");
		VkMemoryRequirements mr;
		vkGetBufferMemoryRequirements(m_dev, b.buf, &mr);
		VkMemoryAllocateInfo ai{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
		ai.allocationSize = mr.size;
		ai.memoryTypeIndex = find_mem(mr.memoryTypeBits, host ? (VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT)
		                                                      : VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
		VKCHECK(vkAllocateMemory(m_dev, &ai, nullptr, &b.mem), "vkAllocateMemory(buffer)");
		vkBindBufferMemory(m_dev, b.buf, b.mem, 0);
		b.size = size;
		if (host) vkMapMemory(m_dev, b.mem, 0, size, 0, reinterpret_cast<void **>(&b.map));
		return true;
	}

	void destroy_buf(Buf &b)
	{
		if (b.map) vkUnmapMemory(m_dev, b.mem);
		if (b.buf) vkDestroyBuffer(m_dev, b.buf, nullptr);
		if (b.mem) vkFreeMemory(m_dev, b.mem, nullptr);
		b = Buf{};
	}

	bool make_image(Img &im, int w, int h, VkFormat fmt, VkImageUsageFlags usage, std::string &err, VkImageAspectFlags aspect = VK_IMAGE_ASPECT_COLOR_BIT)
	{
		VkImageCreateInfo ii{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
		ii.imageType = VK_IMAGE_TYPE_2D; ii.format = fmt; ii.extent = {uint32_t(w), uint32_t(h), 1};
		ii.mipLevels = 1; ii.arrayLayers = 1; ii.samples = VK_SAMPLE_COUNT_1_BIT;
		ii.tiling = VK_IMAGE_TILING_OPTIMAL; ii.usage = usage; ii.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
		VKCHECK(vkCreateImage(m_dev, &ii, nullptr, &im.img), "vkCreateImage");
		VkMemoryRequirements mr;
		vkGetImageMemoryRequirements(m_dev, im.img, &mr);
		VkMemoryAllocateInfo ai{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
		ai.allocationSize = mr.size;
		ai.memoryTypeIndex = find_mem(mr.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
		VKCHECK(vkAllocateMemory(m_dev, &ai, nullptr, &im.mem), "vkAllocateMemory(image)");
		vkBindImageMemory(m_dev, im.img, im.mem, 0);
		VkImageViewCreateInfo vi{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
		vi.image = im.img; vi.viewType = VK_IMAGE_VIEW_TYPE_2D; vi.format = fmt;
		vi.subresourceRange = {aspect, 0, 1, 0, 1};
		VKCHECK(vkCreateImageView(m_dev, &vi, nullptr, &im.view), "vkCreateImageView");
		return true;
	}

	void destroy_img(Img &im)
	{
		if (im.view) vkDestroyImageView(m_dev, im.view, nullptr);
		if (im.img) vkDestroyImage(m_dev, im.img, nullptr);
		if (im.mem) vkFreeMemory(m_dev, im.mem, nullptr);
		im = Img{};
	}

	void barrier(VkImage img, VkImageLayout from, VkImageLayout to, VkPipelineStageFlags ss, VkPipelineStageFlags ds,
	             VkAccessFlags sa, VkAccessFlags da, VkImageAspectFlags aspect = VK_IMAGE_ASPECT_COLOR_BIT)
	{
		VkImageMemoryBarrier b{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER};
		b.oldLayout = from; b.newLayout = to; b.srcAccessMask = sa; b.dstAccessMask = da;
		b.srcQueueFamilyIndex = b.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
		b.image = img; b.subresourceRange = {aspect, 0, 1, 0, 1};
		vkCmdPipelineBarrier(m_cb, ss, ds, 0, 0, nullptr, 0, nullptr, 1, &b);
	}

	// ---- command buffer management ---------------------------------------------------------------
	// The frame's last submission is not waited for at present time: the CPU goes on emulating the next frame while the GPU renders
	// this one. Before anything is recorded or written into the per-frame buffers again, the previous submission must be done.
	// Each of the two slots has its own command buffer, fence and half of the per-frame buffers; one frame is in flight at a
	// time (present() waits for the one before).
	void select_slot(int i)
	{
		m_slot = i;
		m_cb = m_cbs[i];
		m_fence = m_fences[i];
		m_inst_base = size_t(i) * INST_BYTES; m_inst_end = m_inst_base + INST_BYTES;
		m_stage_base = size_t(i) * STAGE_BYTES; m_stage_end = m_stage_base + STAGE_BYTES;
		m_ubo_base = size_t(i) * UBO_BYTES; m_ubo_end = m_ubo_base + UBO_BYTES;
		m_instbuf_off = m_inst_base; m_stage_off = m_stage_base; m_ubo_off = m_ubo_base;
	}

	void reset_offsets() { m_instbuf_off = m_inst_base; m_stage_off = m_stage_base; m_ubo_off = m_ubo_base; }

	void wait_slot(int i)
	{
		if (!m_inflight[i]) return;
		vkWaitForFences(m_dev, 1, &m_fences[i], VK_TRUE, UINT64_MAX);
		if (m_qpool && m_ts_valid[i])
		{
			uint64_t t[2];
			if (vkGetQueryPoolResults(m_dev, m_qpool, uint32_t(i) * 2, 2, sizeof t, t, sizeof(uint64_t), VK_QUERY_RESULT_64_BIT) == VK_SUCCESS)
				m_gpu_ms = double(t[1] - t[0]) * double(m_limits.timestampPeriod) * 1e-6;
			m_ts_valid[i] = false;
		}
		vkResetFences(m_dev, 1, &m_fences[i]);
		m_inflight[i] = false;
	}

	void wait_inflight()
	{
		if (!m_inflight[m_slot]) return;
		wait_slot(m_slot);
		reset_offsets();
	}

	void begin_cb()
	{
		if (m_recording) return;
		wait_inflight();
		vkResetCommandBuffer(m_cb, 0);
		VkCommandBufferBeginInfo bi{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
		bi.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
		vkBeginCommandBuffer(m_cb, &bi);
		m_recording = true;
		if (m_qpool)
		{
			vkCmdResetQueryPool(m_cb, m_qpool, uint32_t(m_slot) * 2, 2);
			vkCmdWriteTimestamp(m_cb, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, m_qpool, uint32_t(m_slot) * 2);
		}
	}

	void submit_wait()
	{
		if (!m_recording) return;
		vkEndCommandBuffer(m_cb);
		VkSubmitInfo sub{VK_STRUCTURE_TYPE_SUBMIT_INFO};
		sub.commandBufferCount = 1; sub.pCommandBuffers = &m_cb;
		vkQueueSubmit(m_q, 1, &sub, m_fence);
		vkWaitForFences(m_dev, 1, &m_fence, VK_TRUE, UINT64_MAX);
		vkResetFences(m_dev, 1, &m_fence);
		m_recording = false;
		reset_offsets();
	}

	uint32_t write_params(const Params &p)
	{
		size_t align = std::max<size_t>(m_limits.minUniformBufferOffsetAlignment, 64);
		if (m_ubo_off + align > m_ubo_end) { CallPhase full("ubo-full", m_slot, (long long)(m_ubo_off - m_ubo_base)); submit_wait(); begin_cb(); }
		std::memcpy(m_ubo.map + m_ubo_off, &p, sizeof(p));
		uint32_t off = uint32_t(m_ubo_off);
		m_ubo_off += align;
		return off;
	}

	void copy_rows_to_image(Img &im, const void *src, size_t row_bytes, int width, int y0, int rows)
	{
		size_t bytes = row_bytes * size_t(rows);
		begin_cb();
		if (m_stage_off + bytes > m_stage_end) { CallPhase full("stage-full", m_slot, (long long)(m_stage_off - m_stage_base)); submit_wait(); begin_cb(); }
		std::memcpy(m_stage.map + m_stage_off, src, bytes);
		barrier(im.img, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT,
		        VK_PIPELINE_STAGE_TRANSFER_BIT, VK_ACCESS_SHADER_READ_BIT, VK_ACCESS_TRANSFER_WRITE_BIT);
		VkBufferImageCopy c{};
		c.bufferOffset = m_stage_off;
		c.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
		c.imageOffset = {0, y0, 0};
		c.imageExtent = {uint32_t(width), uint32_t(rows), 1};
		vkCmdCopyBufferToImage(m_cb, m_stage.buf, im.img, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &c);
		barrier(im.img, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_PIPELINE_STAGE_TRANSFER_BIT,
		        VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, VK_ACCESS_TRANSFER_WRITE_BIT, VK_ACCESS_SHADER_READ_BIT);
		m_stage_off += (bytes + 255) & ~size_t(255);
	}

	// The render pass of a page stays open from one use to the next (end_page_pass leaves it): a race picture of Cruis'n
	// World with soft shadows is some 260 runs of polygons, 170 shadows and the cars, and each was a render pass of its
	// own. It is ended (close_pass) by what cannot stand inside one - another render pass, a barrier, a copy, the end of
	// the command buffer: the macros at the top of this file see to that.
	void close_pass()
	{
		if (m_pass_page < 0) return;
		m_pass_page = -1;
		vkCmdEndRenderPass(m_cb);
	}
	void end_page_pass() {}
	void begin_page_pass(int page, const VkRect2D *scissor = nullptr)
	{
		int sz = page_h(), pw = page_w();
		if (m_pass_page != pidx(page))
		{
			VkRenderPassBeginInfo rb{VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO};
			rb.renderPass = m_rp_page;
			rb.framebuffer = m_page_fb[pidx(page)];
			rb.renderArea = {{0, 0}, {uint32_t(pw), uint32_t(sz)}};
			vkCmdBeginRenderPass(m_cb, &rb, VK_SUBPASS_CONTENTS_INLINE);
			m_pass_page = pidx(page);
		}
		VkViewport vp{0, 0, float(pw), float(sz), 0, 1};
		VkRect2D sc{{0, 0}, {uint32_t(pw), uint32_t(sz)}};
		vkCmdSetViewport(m_cb, 0, 1, &vp);
		vkCmdSetScissor(m_cb, 0, 1, scissor ? scissor : &sc);
	}

	void draw_rect_pass(int page, VkPipeline pipe, VkDescriptorSet set, const Params &p)
	{
		uint32_t dyn = write_params(p);
		begin_page_pass(page);
		vkCmdBindPipeline(m_cb, VK_PIPELINE_BIND_POINT_GRAPHICS, pipe);
		vkCmdBindDescriptorSets(m_cb, VK_PIPELINE_BIND_POINT_GRAPHICS, m_pl, 0, 1, &set, 1, &dyn);
		vkCmdDraw(m_cb, 4, 1, 0, 0);
		end_page_pass();
	}

	// ---- resource creation -------------------------------------------------------------------------
	bool create_buffers(std::string &err)
	{
		// (the instance buffer is also the storage buffer of California Speed's triangles: voodoo_draw)
		return make_buffer(m_instbuf, INST_BYTES * 2, VK_BUFFER_USAGE_VERTEX_BUFFER_BIT | VK_BUFFER_USAGE_STORAGE_BUFFER_BIT, true, err) &&
		       make_buffer(m_stage, STAGE_BYTES * 2, VK_BUFFER_USAGE_TRANSFER_SRC_BIT, true, err) &&
		       make_buffer(m_ubo, UBO_BYTES * 2, VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT, true, err);
	}

	bool make_array_image(Img &im, int w, int h, int layers, std::string &err, VkFormat format = VK_FORMAT_R8G8B8A8_UNORM, int mips = 1)
	{
		VkImageCreateInfo ii{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
		ii.imageType = VK_IMAGE_TYPE_2D; ii.format = format; ii.extent = {uint32_t(w), uint32_t(h), 1};
		ii.mipLevels = uint32_t(mips); ii.arrayLayers = uint32_t(layers); ii.samples = VK_SAMPLE_COUNT_1_BIT;
		ii.tiling = VK_IMAGE_TILING_OPTIMAL; ii.usage = VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT; ii.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
		VKCHECK(vkCreateImage(m_dev, &ii, nullptr, &im.img), "vkCreateImage(array)");
		VkMemoryRequirements mr;
		vkGetImageMemoryRequirements(m_dev, im.img, &mr);
		VkMemoryAllocateInfo ai{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
		ai.allocationSize = mr.size;
		ai.memoryTypeIndex = find_mem(mr.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
		VKCHECK(vkAllocateMemory(m_dev, &ai, nullptr, &im.mem), "vkAllocateMemory(array)");
		vkBindImageMemory(m_dev, im.img, im.mem, 0);
		VkImageViewCreateInfo vi{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
		vi.image = im.img; vi.viewType = VK_IMAGE_VIEW_TYPE_2D_ARRAY; vi.format = ii.format;
		vi.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, uint32_t(mips), 0, uint32_t(layers)};
		VKCHECK(vkCreateImageView(m_dev, &vi, nullptr, &im.view), "vkCreateImageView(array)");
		return true;
	}

	bool create_static_images(std::string &err)
	{
		const VkImageUsageFlags u = VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT;
		if (!make_image(m_tex_ram, 256, 16384, VK_FORMAT_R8_UINT, u, err)) return false;
		if (!make_image(m_tex_pal, 256, 128, VK_FORMAT_B8G8R8A8_UNORM, u, err)) return false;
		if (!make_image(m_tex_ovl, 512, 512, VK_FORMAT_R16_UINT, u, err)) return false;
		if (!make_array_image(m_repl, 1, 1, 1, err)) return false;   // placeholders until a replacement pack is loaded
		if (!make_array_image(m_ref, 1, 1, 1, err)) return false;
		for (Repl &r : m_repl_more)
		{
			if (!make_array_image(r.img, 1, 1, 1, err)) return false;
			first_layout(r.img, 1, 1);
		}
		begin_cb();
		for (Img *im : {&m_tex_ram, &m_tex_pal, &m_tex_ovl, &m_repl, &m_ref})
			barrier(im->img, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT,
			        VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, 0, VK_ACCESS_SHADER_READ_BIT);
		submit_wait();
		return true;
	}

	bool create_samplers(std::string &err)
	{
		VkSamplerCreateInfo si{VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO};
		si.magFilter = si.minFilter = VK_FILTER_NEAREST;
		si.mipmapMode = VK_SAMPLER_MIPMAP_MODE_NEAREST;
		si.addressModeU = si.addressModeV = si.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
		VKCHECK(vkCreateSampler(m_dev, &si, nullptr, &m_samp_nearest), "sampler");
		si.magFilter = si.minFilter = VK_FILTER_LINEAR;
		VKCHECK(vkCreateSampler(m_dev, &si, nullptr, &m_samp_linear), "sampler");
		// (linear, clamped, with the smaller levels and the anisotropic filter: the atlas of a texture pack)
		si.mipmapMode = VK_SAMPLER_MIPMAP_MODE_LINEAR; si.maxLod = VK_LOD_CLAMP_NONE;
		si.anisotropyEnable = m_has_aniso ? VK_TRUE : VK_FALSE; si.maxAnisotropy = 16.0f;
		VKCHECK(vkCreateSampler(m_dev, &si, nullptr, &m_samp_rep), "sampler");
		return true;
	}

	bool create_render_passes(std::string &err)
	{
		// page pass: load existing content, stay in SHADER_READ_ONLY between uses
		VkAttachmentDescription a{};
		a.format = VK_FORMAT_R8G8B8A8_UNORM; a.samples = VK_SAMPLE_COUNT_1_BIT;
		a.loadOp = VK_ATTACHMENT_LOAD_OP_LOAD; a.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
		a.stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE; a.stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
		a.initialLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL; a.finalLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
		// ...with the depth buffer that holds the quads' drawing order (see occlude), kept between uses
		VkAttachmentDescription pa[2] = {a, a};
		pa[1].format = kDepthFormat;
		pa[1].initialLayout = pa[1].finalLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;
		VkAttachmentReference ref{0, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL};
		VkAttachmentReference dref{1, VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL};
		VkSubpassDescription sp{};
		sp.pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS; sp.colorAttachmentCount = 1; sp.pColorAttachments = &ref;
		sp.pDepthStencilAttachment = &dref;
		const VkPipelineStageFlags depth_st = VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT;
		const VkAccessFlags depth_ac = VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_READ_BIT | VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;
		VkSubpassDependency deps[2]{};
		deps[0].srcSubpass = VK_SUBPASS_EXTERNAL; deps[0].dstSubpass = 0;
		deps[0].srcStageMask = VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT | VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT | VK_PIPELINE_STAGE_TRANSFER_BIT | depth_st;
		deps[0].dstStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT | VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT | depth_st;
		deps[0].srcAccessMask = VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT | VK_ACCESS_TRANSFER_WRITE_BIT | depth_ac;
		deps[0].dstAccessMask = VK_ACCESS_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT | VK_ACCESS_SHADER_READ_BIT | depth_ac;
		deps[1].srcSubpass = 0; deps[1].dstSubpass = VK_SUBPASS_EXTERNAL;
		deps[1].srcStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT | depth_st;
		deps[1].dstStageMask = VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT | VK_PIPELINE_STAGE_TRANSFER_BIT | VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT | depth_st;
		deps[1].srcAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT | depth_ac;
		deps[1].dstAccessMask = VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_TRANSFER_READ_BIT | VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT | depth_ac;
		VkRenderPassCreateInfo rp{VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO};
		rp.attachmentCount = 2; rp.pAttachments = pa; rp.subpassCount = 1; rp.pSubpasses = &sp;
		rp.dependencyCount = 2; rp.pDependencies = deps;
		VKCHECK(vkCreateRenderPass(m_dev, &rp, nullptr, &m_rp_page), "render pass (page)");

		// shadow mask pass: cleared every use, sampled afterwards
		{
			VkAttachmentDescription ma = a;
			ma.format = VK_FORMAT_R8_UNORM; ma.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
			ma.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED; ma.finalLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
			VkSubpassDependency md[2]{};
			md[0].srcSubpass = VK_SUBPASS_EXTERNAL; md[0].dstSubpass = 0;
			md[0].srcStageMask = VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT; md[0].dstStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
			// (read as well: the pass that keeps what the target holds, below, loads it, and the pipelines made for this
			// pass are used in both, so the two must agree in this)
			md[0].dstAccessMask = VK_ACCESS_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
			md[1].srcSubpass = 0; md[1].dstSubpass = VK_SUBPASS_EXTERNAL;
			md[1].srcStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT; md[1].dstStageMask = VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT;
			md[1].srcAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT; md[1].dstAccessMask = VK_ACCESS_SHADER_READ_BIT;
			VkRenderPassCreateInfo mr = rp;
			mr.attachmentCount = 1; mr.pAttachments = &ma; mr.pDependencies = md;
			VkSubpassDescription msp = sp; msp.pDepthStencilAttachment = nullptr;
			mr.pSubpasses = &msp;
			VKCHECK(vkCreateRenderPass(m_dev, &mr, nullptr, &m_rp_mask), "render pass (mask)");
			// (the same, keeping what the target holds: for the layers of shadow_round)
			ma.loadOp = VK_ATTACHMENT_LOAD_OP_LOAD; ma.initialLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
			VKCHECK(vkCreateRenderPass(m_dev, &mr, nullptr, &m_rp_maskl), "render pass (mask layers)");
		}

		// swapchain pass: clear, present
		uint32_t fn = 0;
		vkGetPhysicalDeviceSurfaceFormatsKHR(m_pd, m_surf, &fn, nullptr);
		std::vector<VkSurfaceFormatKHR> fmts(fn);
		vkGetPhysicalDeviceSurfaceFormatsKHR(m_pd, m_surf, &fn, fmts.data());
		m_sc_fmt = fmts.empty() ? VkSurfaceFormatKHR{VK_FORMAT_B8G8R8A8_UNORM, VK_COLOR_SPACE_SRGB_NONLINEAR_KHR} : fmts[0];
		for (auto &f : fmts)
			if (f.format == VK_FORMAT_B8G8R8A8_UNORM && f.colorSpace == VK_COLOR_SPACE_SRGB_NONLINEAR_KHR) m_sc_fmt = f;
		VkAttachmentDescription sa{};
		sa.format = m_sc_fmt.format; sa.samples = VK_SAMPLE_COUNT_1_BIT;
		sa.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR; sa.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
		sa.stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE; sa.stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
		sa.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED; sa.finalLayout = VK_IMAGE_LAYOUT_PRESENT_SRC_KHR;
		VkSubpassDependency sd{};
		sd.srcSubpass = VK_SUBPASS_EXTERNAL; sd.dstSubpass = 0;
		sd.srcStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT; sd.dstStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
		sd.dstAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
		VkRenderPassCreateInfo sp2 = rp;
		VkSubpassDescription ssp = sp; ssp.pDepthStencilAttachment = nullptr;
		sp2.attachmentCount = 1; sp2.pAttachments = &sa; sp2.dependencyCount = 1; sp2.pDependencies = &sd; sp2.pSubpasses = &ssp;
		VKCHECK(vkCreateRenderPass(m_dev, &sp2, nullptr, &m_rp_swap), "render pass (swap)");
		return true;
	}

	bool create_descriptors(std::string &err)
	{
		VkDescriptorSetLayoutBinding b[5]{};
		b[0] = {0, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr};
		b[1] = {1, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr};
		b[2] = {3, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC, 1, VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, nullptr};
		b[3] = {2, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr};
		b[4] = {4, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr};
		VkDescriptorSetLayoutCreateInfo li{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
		li.bindingCount = 5; li.pBindings = b;
		VKCHECK(vkCreateDescriptorSetLayout(m_dev, &li, nullptr, &m_dsl), "descriptor set layout");
		VkPipelineLayoutCreateInfo pli{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
		pli.setLayoutCount = 1; pli.pSetLayouts = &m_dsl;
		VKCHECK(vkCreatePipelineLayout(m_dev, &pli, nullptr, &m_pl), "pipeline layout");

		// (two sets more for Cruis'n Exotica's, made when it first draws: zeus_resources)
		VkDescriptorPoolSize ps[2] = {{VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 45 + 10 * kShadowLayers}, {VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC, 9 + 2 * kShadowLayers}};
		VkDescriptorPoolCreateInfo pi{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};
		pi.maxSets = 9 + 2 * kShadowLayers; pi.poolSizeCount = 2; pi.pPoolSizes = ps;
		VKCHECK(vkCreateDescriptorPool(m_dev, &pi, nullptr, &m_dpool), "descriptor pool");
		VkDescriptorSetLayout layouts[7] = {m_dsl, m_dsl, m_dsl, m_dsl, m_dsl, m_dsl, m_dsl};
		VkDescriptorSet sets[7];
		VkDescriptorSetAllocateInfo ai{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};
		ai.descriptorPool = m_dpool; ai.descriptorSetCount = 7; ai.pSetLayouts = layouts;
		VKCHECK(vkAllocateDescriptorSets(m_dev, &ai, sets), "vkAllocateDescriptorSets");
		{
			VkDescriptorSetLayout ll[2 * kShadowLayers];
			for (VkDescriptorSetLayout &l : ll) l = m_dsl;
			VkDescriptorSetAllocateInfo al{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};
			al.descriptorPool = m_dpool; al.descriptorSetCount = 2 * kShadowLayers; al.pSetLayouts = ll;
			VKCHECK(vkAllocateDescriptorSets(m_dev, &al, &m_set_maskl[0][0]), "vkAllocateDescriptorSets (mask layers)");
		}
		m_set_quad = sets[0]; m_set_ovl = sets[1]; m_set_present[0] = sets[2]; m_set_present[1] = sets[3]; m_set_shadow = sets[4]; m_set_shadow2 = sets[5]; m_set_bezel = sets[6];

		write_set(m_set_quad, m_tex_ram.view, m_samp_nearest, m_tex_pal.view, m_samp_nearest);
		write_set(m_set_ovl, m_tex_ovl.view, m_samp_nearest, m_tex_pal.view, m_samp_nearest);
		return true;
	}

	void write_set(VkDescriptorSet set, VkImageView v0, VkSampler s0, VkImageView v1, VkSampler s1)
	{
		VkDescriptorImageInfo i0{s0, v0, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
		VkDescriptorImageInfo i1{s1, v1, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
		VkDescriptorBufferInfo bi{m_ubo.buf, 0, sizeof(Params)};
		VkDescriptorImageInfo i2{m_samp_rep, m_repl.view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
		VkDescriptorImageInfo i3{m_samp_nearest, m_ref.view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
		VkWriteDescriptorSet w[5]{};
		for (int i = 0; i < 5; i++) { w[i].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET; w[i].dstSet = set; w[i].descriptorCount = 1; }
		w[0].dstBinding = 0; w[0].descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER; w[0].pImageInfo = &i0;
		w[1].dstBinding = 1; w[1].descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER; w[1].pImageInfo = &i1;
		w[2].dstBinding = 3; w[2].descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC; w[2].pBufferInfo = &bi;
		w[3].dstBinding = 2; w[3].descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER; w[3].pImageInfo = &i2;
		w[4].dstBinding = 4; w[4].descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER; w[4].pImageInfo = &i3;
		vkUpdateDescriptorSets(m_dev, 5, w, 0, nullptr);
	}

	void rewrite_sets()
	{
		write_set(m_set_quad, m_tex_ram.view, m_samp_nearest, m_tex_pal.view, m_samp_nearest);
		if (m_set_zeus != VK_NULL_HANDLE) write_set(m_set_zeus, m_ztex_wave.view, m_samp_nearest, m_ztex_pal.view, m_samp_nearest);   // (its replacement pictures)
		write_set(m_set_ovl, m_tex_ovl.view, m_samp_nearest, m_tex_pal.view, m_samp_nearest);
		write_present_sets();
		if (m_vd_set_draw[0] != VK_NULL_HANDLE) voodoo_write_sets();   // (its replacement pictures)
	}

	void write_present_sets()
	{
		VkSampler s = m_opt.smooth_output ? m_samp_linear : m_samp_nearest;
		if (m_mask.view) write_set(m_set_shadow, m_mask.view, m_samp_linear, m_tex_pal.view, m_samp_nearest);
		if (m_mask2.view) write_set(m_set_shadow2, m_mask2.view, m_samp_linear, m_tex_pal.view, m_samp_nearest);
		for (int i = 0; i < 2 * kShadowLayers; i++)
			if (m_maskl[i / 2][i & 1].view) write_set(m_set_maskl[i / 2][i & 1], m_maskl[i / 2][i & 1].view, m_samp_linear, m_tex_pal.view, m_samp_nearest);
		if (m_disp.view) write_set(m_set_present[0], m_disp.view, s, m_tex_pal.view, m_samp_nearest);
		if (m_bezel_img.view) write_set(m_set_bezel, m_bezel_img.view, m_samp_linear, m_tex_pal.view, m_samp_nearest);
	}

	VkShaderModule make_module(const uint32_t *code, size_t bytes)
	{
		VkShaderModuleCreateInfo mi{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};
		mi.codeSize = bytes; mi.pCode = code;
		VkShaderModule m = VK_NULL_HANDLE;
		vkCreateShaderModule(m_dev, &mi, nullptr, &m);
		return m;
	}

	// depth: 0 = none, 1 = the quads (pass where the stored place is not later: GEQUAL, nothing written), 2 = the occluders
	// (write the place where it is later than the stored one, no colour), 4 = the quads of draw_where (pass where the
	// stored place is not earlier, nothing written), 5 = its cover (the occluders, written whatever is stored)
	// corners: the options menu's triangles (lists of corners of kMenuCorner bytes: place, texture place, colour)
	bool make_pipeline(VkPipeline &out, VkRenderPass rp, VkShaderModule vs, VkShaderModule fs, bool instanced, std::string &err, bool blend = false, int depth = 0,
	                   bool corners = false)
	{
		VkPipelineShaderStageCreateInfo st[2]{};
		st[0] = {VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, nullptr, 0, VK_SHADER_STAGE_VERTEX_BIT, vs, "main", nullptr};
		st[1] = {VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, nullptr, 0, VK_SHADER_STAGE_FRAGMENT_BIT, fs, "main", nullptr};

		VkVertexInputBindingDescription bind{0, sizeof(GpuQuad), VK_VERTEX_INPUT_RATE_INSTANCE};
		VkVertexInputAttributeDescription at[6]{};
		for (uint32_t i = 0; i < 4; i++) at[i] = {i, 0, VK_FORMAT_R32G32B32A32_SFLOAT, i * 16};
		at[4] = {4, 0, VK_FORMAT_R32G32B32A32_UINT, 64};
		at[5] = {5, 0, VK_FORMAT_R32G32B32A32_SFLOAT, 80};
		VkPipelineVertexInputStateCreateInfo vi{VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO};
		if (instanced) { vi.vertexBindingDescriptionCount = 1; vi.pVertexBindingDescriptions = &bind; vi.vertexAttributeDescriptionCount = 6; vi.pVertexAttributeDescriptions = at; }
		if (corners)
		{
			bind = {0, uint32_t(kMenuCorner), VK_VERTEX_INPUT_RATE_VERTEX};
			at[0] = {0, 0, VK_FORMAT_R32G32_SFLOAT, 0};
			at[1] = {1, 0, VK_FORMAT_R32G32_SFLOAT, 8};
			at[2] = {2, 0, VK_FORMAT_R8G8B8A8_UNORM, 16};
			vi.vertexBindingDescriptionCount = 1; vi.pVertexBindingDescriptions = &bind; vi.vertexAttributeDescriptionCount = 3; vi.pVertexAttributeDescriptions = at;
		}

		VkPipelineInputAssemblyStateCreateInfo ia{VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO};
		ia.topology = corners ? VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST : VK_PRIMITIVE_TOPOLOGY_TRIANGLE_STRIP;
		VkPipelineViewportStateCreateInfo vp{VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO};
		vp.viewportCount = 1; vp.scissorCount = 1;
		VkPipelineRasterizationStateCreateInfo rs{VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO};
		rs.polygonMode = VK_POLYGON_MODE_FILL; rs.cullMode = VK_CULL_MODE_NONE; rs.frontFace = VK_FRONT_FACE_COUNTER_CLOCKWISE; rs.lineWidth = 1.0f;
		// (6, 7: draw_depth's occluders - depth only - and an object whose parts keep their order - no depth written)
		rs.depthClampEnable = (depth == 3 || depth == 6 || depth == 7) && m_has_clamp ? VK_TRUE : VK_FALSE;
		VkPipelineMultisampleStateCreateInfo ms{VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO};
		ms.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;
		VkPipelineColorBlendAttachmentState cba{};
		cba.colorWriteMask = depth == 2 || depth == 5 || depth == 6 ? 0 : (VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT | VK_COLOR_COMPONENT_B_BIT | VK_COLOR_COMPONENT_A_BIT);
		VkPipelineDepthStencilStateCreateInfo dss{VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO};
		dss.depthTestEnable = depth != 0 ? VK_TRUE : VK_FALSE;
		dss.depthWriteEnable = depth == 2 || depth == 3 || depth == 5 || depth == 6 ? VK_TRUE : VK_FALSE;   // (2: the occluders; 3: draw_depth, the quads' own depth)
		dss.depthCompareOp = depth == 2 ? VK_COMPARE_OP_GREATER : depth == 4 ? VK_COMPARE_OP_LESS_OR_EQUAL : depth == 5 ? VK_COMPARE_OP_ALWAYS : VK_COMPARE_OP_GREATER_OR_EQUAL;
		if (blend)
		{
			cba.blendEnable = VK_TRUE;
			cba.srcColorBlendFactor = VK_BLEND_FACTOR_SRC_ALPHA; cba.dstColorBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
			cba.colorBlendOp = VK_BLEND_OP_ADD;
			cba.srcAlphaBlendFactor = VK_BLEND_FACTOR_ZERO; cba.dstAlphaBlendFactor = VK_BLEND_FACTOR_ONE;
			cba.alphaBlendOp = VK_BLEND_OP_ADD;
		}
		VkPipelineColorBlendStateCreateInfo cb{VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO};
		cb.attachmentCount = 1; cb.pAttachments = &cba;
		VkDynamicState dyn[2] = {VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR};
		VkPipelineDynamicStateCreateInfo ds{VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO};
		ds.dynamicStateCount = 2; ds.pDynamicStates = dyn;

		VkGraphicsPipelineCreateInfo gp{VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO};
		gp.stageCount = 2; gp.pStages = st; gp.pVertexInputState = &vi; gp.pInputAssemblyState = &ia;
		gp.pViewportState = &vp; gp.pRasterizationState = &rs; gp.pMultisampleState = &ms; gp.pColorBlendState = &cb;
		gp.pDepthStencilState = rp == m_rp_page ? &dss : nullptr;
		gp.pDynamicState = &ds; gp.layout = m_pl; gp.renderPass = rp;
		VKCHECK(vkCreateGraphicsPipelines(m_dev, VK_NULL_HANDLE, 1, &gp, nullptr, &out), "vkCreateGraphicsPipelines");
		return true;
	}

	bool create_pipelines(std::string &err)
	{
		VkShaderModule qv = make_module(spv_quad_vert, sizeof(spv_quad_vert));
		VkShaderModule qf = make_module(spv_quad_frag, sizeof(spv_quad_frag));
		VkShaderModule rv = make_module(spv_rect_vert, sizeof(spv_rect_vert));
		VkShaderModule pf = make_module(spv_present_frag, sizeof(spv_present_frag));
		VkShaderModule of = make_module(spv_overlay_frag, sizeof(spv_overlay_frag));
		VkShaderModule sm = make_module(spv_shadow_mask_frag, sizeof(spv_shadow_mask_frag));
		VkShaderModule sc = make_module(spv_shadow_comp_frag, sizeof(spv_shadow_comp_frag));
		VkShaderModule sb = make_module(spv_shadow_blur_frag, sizeof(spv_shadow_blur_frag));
		VkShaderModule oc = make_module(spv_occluder_frag, sizeof(spv_occluder_frag));
		VkShaderModule ql = make_module(spv_quad_frag_late, sizeof(spv_quad_frag_late));
		VkShaderModule mv = make_module(spv_menu_vert, sizeof(spv_menu_vert));
		VkShaderModule mf = make_module(spv_menu_frag, sizeof(spv_menu_frag));
		bool ok = make_pipeline(m_pipe_quad, m_rp_page, qv, qf, true, err, false, 1) &&
		          make_pipeline(m_pipe_quad_blend, m_rp_page, qv, qf, true, err, true, 1) &&
		          make_pipeline(m_pipe_quad_late, m_rp_page, qv, ql, true, err, false, 3) &&
		          make_pipeline(m_pipe_quad_late_occ, m_rp_page, qv, ql, true, err, false, 6) &&
		          make_pipeline(m_pipe_quad_late_order, m_rp_page, qv, ql, true, err, false, 7) &&
		          make_pipeline(m_pipe_quad_where, m_rp_page, qv, qf, true, err, false, 4) &&
		          make_pipeline(m_pipe_occ_always, m_rp_page, qv, oc, true, err, false, 5) &&
		          make_pipeline(m_pipe_occ, m_rp_page, qv, oc, true, err, false, 2) &&
		          make_pipeline(m_pipe_smask, m_rp_mask, qv, sm, true, err) &&
		          make_pipeline(m_pipe_scomp, m_rp_page, rv, sc, false, err, true) &&
		          make_pipeline(m_pipe_sblur, m_rp_mask, rv, sb, false, err) &&
		          make_pipeline(m_pipe_ovl, m_rp_page, rv, of, false, err) &&
		          make_pipeline(m_pipe_present, m_rp_swap, rv, pf, false, err) &&
		          make_pipeline(m_pipe_menu, m_rp_swap, mv, mf, false, err, true, 0, true);
		for (VkShaderModule m : {qv, qf, rv, pf, of, sm, sc, sb, oc, ql, mv, mf}) vkDestroyShaderModule(m_dev, m, nullptr);
		return ok;
	}

	bool create_pages(std::string &err)
	{
		int sz = page_h(), pw = page_w();
		for (int i = 0; i < pages(); i++)
		{
			if (!make_image(m_page[i], pw, sz, VK_FORMAT_R8G8B8A8_UNORM,
			                VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT |
			                    VK_IMAGE_USAGE_TRANSFER_DST_BIT, err))
				return false;
			if (!make_image(m_depth[i], pw, sz, kDepthFormat, VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT, err, VK_IMAGE_ASPECT_DEPTH_BIT))
				return false;   // the quads' drawing order, see occlude
			VkImageView att[2] = {m_page[i].view, m_depth[i].view};
			VkFramebufferCreateInfo fi{VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO};
			fi.renderPass = m_rp_page; fi.attachmentCount = 2; fi.pAttachments = att;
			fi.width = uint32_t(pw); fi.height = uint32_t(sz); fi.layers = 1;
			VKCHECK(vkCreateFramebuffer(m_dev, &fi, nullptr, &m_page_fb[i]), "framebuffer");
			m_depth_next[i] = 1; m_occ_left[i] = 0;
		}
		if (!make_image(m_disp, pw, sz, VK_FORMAT_R8G8B8A8_UNORM,
		                VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT, err))
			return false;
		// the two shadow masks (see draw_shadows)
		for (int i = 0; i < 2; i++)
		{
			Img &img = i ? m_mask2 : m_mask;
			if (!make_image(img, mask_w(), mask_h(), VK_FORMAT_R8_UNORM, VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT, err)) return false;
			VkFramebufferCreateInfo fi{VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO};
			fi.renderPass = m_rp_mask; fi.attachmentCount = 1; fi.pAttachments = &img.view;
			fi.width = uint32_t(mask_w()); fi.height = uint32_t(mask_h()); fi.layers = 1;
			VKCHECK(vkCreateFramebuffer(m_dev, &fi, nullptr, i ? &m_mask2_fb : &m_mask_fb), "framebuffer (mask)");
		}
		// (and the pairs of masks the announced batches are prepared in, see shadow_round; none for hard shadows, whose
		// masks are as large as the page)
		m_splan.clear();
		for (int i = 0; i < 2 * kShadowLayers && mask_scale(m_opt) <= 2; i++)
		{
			Img &img = m_maskl[i / 2][i & 1];
			if (!make_image(img, mask_w(), mask_h(), VK_FORMAT_R8_UNORM, VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT, err)) return false;
			VkFramebufferCreateInfo fi{VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO};
			fi.renderPass = (i & 1) ? m_rp_maskl : m_rp_mask; fi.attachmentCount = 1; fi.pAttachments = &img.view;
			fi.width = uint32_t(mask_w()); fi.height = uint32_t(mask_h()); fi.layers = 1;
			VKCHECK(vkCreateFramebuffer(m_dev, &fi, nullptr, &m_maskl_fb[i / 2][i & 1]), "framebuffer (mask layer)");
		}
		begin_cb();
		for (int i = 0; i < kShadowLayers; i++)
			if (m_maskl[i][1].img)
				barrier(m_maskl[i][1].img, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT,
				        VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, 0, VK_ACCESS_SHADER_READ_BIT);
		{
			barrier(m_disp.img, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT,
			        VK_PIPELINE_STAGE_TRANSFER_BIT, 0, VK_ACCESS_TRANSFER_WRITE_BIT);
			VkClearColorValue cc{{0, 0, 0, 1}};
			VkImageSubresourceRange rg{VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
			vkCmdClearColorImage(m_cb, m_disp.img, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, &cc, 1, &rg);
			barrier(m_disp.img, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
			        VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, VK_ACCESS_TRANSFER_WRITE_BIT, VK_ACCESS_SHADER_READ_BIT);
		}
		for (int i = 0; i < pages(); i++)
		{
			barrier(m_page[i].img, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT,
			        VK_PIPELINE_STAGE_TRANSFER_BIT, 0, VK_ACCESS_TRANSFER_WRITE_BIT);
			VkClearColorValue cc{{0, 0, 0, 1}};
			VkImageSubresourceRange rg{VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
			vkCmdClearColorImage(m_cb, m_page[i].img, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, &cc, 1, &rg);
			barrier(m_page[i].img, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
			        VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, VK_ACCESS_TRANSFER_WRITE_BIT, VK_ACCESS_SHADER_READ_BIT);
			barrier(m_depth[i].img, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT,
			        VK_PIPELINE_STAGE_TRANSFER_BIT, 0, VK_ACCESS_TRANSFER_WRITE_BIT, VK_IMAGE_ASPECT_DEPTH_BIT);
			VkClearDepthStencilValue cd{0.0f, 0};
			VkImageSubresourceRange rd{VK_IMAGE_ASPECT_DEPTH_BIT, 0, 1, 0, 1};
			vkCmdClearDepthStencilImage(m_cb, m_depth[i].img, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, &cd, 1, &rd);
			barrier(m_depth[i].img, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL, VK_PIPELINE_STAGE_TRANSFER_BIT,
			        VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT, VK_ACCESS_TRANSFER_WRITE_BIT, VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_READ_BIT | VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT, VK_IMAGE_ASPECT_DEPTH_BIT);
		}
		submit_wait();
		write_present_sets();
		return true;
	}

	void destroy_pages()
	{
		for (int i = 0; i < 3; i++)
		{
			if (m_page_fb[i]) { vkDestroyFramebuffer(m_dev, m_page_fb[i], nullptr); m_page_fb[i] = VK_NULL_HANDLE; }
			destroy_img(m_page[i]);
			destroy_img(m_depth[i]);
		}
		if (m_mask_fb) { vkDestroyFramebuffer(m_dev, m_mask_fb, nullptr); m_mask_fb = VK_NULL_HANDLE; }
		if (m_mask2_fb) { vkDestroyFramebuffer(m_dev, m_mask2_fb, nullptr); m_mask2_fb = VK_NULL_HANDLE; }
		destroy_img(m_mask);
		destroy_img(m_mask2);
		for (int i = 0; i < 2 * kShadowLayers; i++)
		{
			VkFramebuffer &fb = m_maskl_fb[i / 2][i & 1];
			if (fb) { vkDestroyFramebuffer(m_dev, fb, nullptr); fb = VK_NULL_HANDLE; }
			destroy_img(m_maskl[i / 2][i & 1]);
		}
		destroy_img(m_disp);
	}

	bool create_swapchain(std::string &err)
	{
		vkDeviceWaitIdle(m_dev);
		destroy_swapchain();
		VkSurfaceCapabilitiesKHR caps;
		VKCHECK(vkGetPhysicalDeviceSurfaceCapabilitiesKHR(m_pd, m_surf, &caps), "surface caps");
		VkExtent2D ext = caps.currentExtent;
		if (ext.width == 0xffffffffu) ext = {uint32_t(m_win_w), uint32_t(m_win_h)};
		if (ext.width == 0 || ext.height == 0) { m_sc_dirty = true; return true; }

		uint32_t pn = 0;
		vkGetPhysicalDeviceSurfacePresentModesKHR(m_pd, m_surf, &pn, nullptr);
		std::vector<VkPresentModeKHR> modes(pn);
		vkGetPhysicalDeviceSurfacePresentModesKHR(m_pd, m_surf, &pn, modes.data());
		VkPresentModeKHR mode = VK_PRESENT_MODE_FIFO_KHR;
		if (!m_opt.vsync)
		{
			for (auto m : modes) if (m == VK_PRESENT_MODE_IMMEDIATE_KHR) mode = m;
			if (mode == VK_PRESENT_MODE_FIFO_KHR)
				for (auto m : modes) if (m == VK_PRESENT_MODE_MAILBOX_KHR) mode = m;
		}

		uint32_t count = std::max(caps.minImageCount + 1, 3u);
		if (caps.maxImageCount) count = std::min(count, caps.maxImageCount);
		VkSwapchainCreateInfoKHR sci{VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR};
		sci.surface = m_surf; sci.minImageCount = count; sci.imageFormat = m_sc_fmt.format; sci.imageColorSpace = m_sc_fmt.colorSpace;
		sci.imageExtent = ext; sci.imageArrayLayers = 1; sci.imageUsage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT;
		// (read_window copies from the images, where the surface allows that)
		m_sc_readable = (caps.supportedUsageFlags & VK_IMAGE_USAGE_TRANSFER_SRC_BIT) != 0;
		if (m_sc_readable) sci.imageUsage |= VK_IMAGE_USAGE_TRANSFER_SRC_BIT;
		sci.imageSharingMode = VK_SHARING_MODE_EXCLUSIVE; sci.preTransform = caps.currentTransform;
		sci.compositeAlpha = VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR; sci.presentMode = mode; sci.clipped = VK_TRUE;
		m_sc_fifo = mode == VK_PRESENT_MODE_FIFO_KHR;
		m_present_id = 0; m_last_paced_id = 0;   // (a new swapchain counts its presents anew)
		VKCHECK(vkCreateSwapchainKHR(m_dev, &sci, nullptr, &m_sc), "vkCreateSwapchainKHR");
		m_sc_ext = ext;

		uint32_t n = 0;
		vkGetSwapchainImagesKHR(m_dev, m_sc, &n, nullptr);
		m_sc_img.resize(n);
		m_sem_rel_img.resize(n);
		for (uint32_t i = 0; i < n; i++)
		{
			VkSemaphoreCreateInfo semi{VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO};
			VKCHECK(vkCreateSemaphore(m_dev, &semi, nullptr, &m_sem_rel_img[i]), "semaphore");
		}
		vkGetSwapchainImagesKHR(m_dev, m_sc, &n, m_sc_img.data());
		m_sc_view.resize(n); m_sc_fb.resize(n);
		for (uint32_t i = 0; i < n; i++)
		{
			VkImageViewCreateInfo vi{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
			vi.image = m_sc_img[i]; vi.viewType = VK_IMAGE_VIEW_TYPE_2D; vi.format = m_sc_fmt.format;
			vi.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
			VKCHECK(vkCreateImageView(m_dev, &vi, nullptr, &m_sc_view[i]), "swapchain view");
			VkFramebufferCreateInfo fi{VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO};
			fi.renderPass = m_rp_swap; fi.attachmentCount = 1; fi.pAttachments = &m_sc_view[i];
			fi.width = ext.width; fi.height = ext.height; fi.layers = 1;
			VKCHECK(vkCreateFramebuffer(m_dev, &fi, nullptr, &m_sc_fb[i]), "swapchain framebuffer");
		}
		m_sc_dirty = false;
		return true;
	}

	void destroy_swapchain()
	{
		for (VkSemaphore sm : m_sem_rel_img) vkDestroySemaphore(m_dev, sm, nullptr);
		m_sem_rel_img.clear();
		for (auto f : m_sc_fb) vkDestroyFramebuffer(m_dev, f, nullptr);
		for (auto v : m_sc_view) vkDestroyImageView(m_dev, v, nullptr);
		m_sc_fb.clear(); m_sc_view.clear(); m_sc_img.clear();
		if (m_sc) { vkDestroySwapchainKHR(m_dev, m_sc, nullptr); m_sc = VK_NULL_HANDLE; }
	}

	HWND m_hwnd = nullptr;
	VideoOptions m_opt;
	int m_win_w = 1, m_win_h = 1;

	VkInstance m_inst = VK_NULL_HANDLE;
	VkSurfaceKHR m_surf = VK_NULL_HANDLE;
	VkPhysicalDevice m_pd = VK_NULL_HANDLE;
	VkPhysicalDeviceLimits m_limits{};
	VkPhysicalDeviceMemoryProperties m_memprops{};
	VkDevice m_dev = VK_NULL_HANDLE;
	VkQueue m_q = VK_NULL_HANDLE;
	uint32_t m_qfam = 0;
	int m_score = 0;
	char m_devname[256] = {};

	VkCommandPool m_pool = VK_NULL_HANDLE;
	VkCommandBuffer m_cb = VK_NULL_HANDLE;
	VkFence m_fence = VK_NULL_HANDLE;
	VkSemaphore m_sem_acq = VK_NULL_HANDLE, m_sem_rel = VK_NULL_HANDLE;
	bool m_recording = false, m_inflight[2] = {false, false};
	VkCommandBuffer m_cbs[2] = {VK_NULL_HANDLE, VK_NULL_HANDLE};
	VkFence m_fences[2] = {VK_NULL_HANDLE, VK_NULL_HANDLE};
	int m_slot = 0;
	VkQueryPool m_qpool = VK_NULL_HANDLE;
	bool m_ts_valid[2] = {false, false};
	double m_gpu_ms = -1.0;
	size_t m_inst_base = 0, m_inst_end = 0, m_stage_base = 0, m_stage_end = 0, m_ubo_base = 0, m_ubo_end = 0;
	std::vector<VkSemaphore> m_sem_rel_img;   // one per swapchain image (the presentation engine may still hold the previous one)

	// ---- Cruis'n Exotica's Zeus 2 (video_backend.h, src/video/zeus2_gpu.cpp), as gl_backend.cpp draws it ----------
	bool zeus_supported() const override { return m_has_dual; }

	bool zeus_resources()
	{
		if (m_zeus_ready) return m_pipe_zeus[0] != VK_NULL_HANDLE;
		m_zeus_ready = true;
		std::string err;
		const VkImageUsageFlags u = VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT;
		if (!make_image(m_ztex_wave, 2048, 2048, VK_FORMAT_R32_UINT, u, err) || !make_image(m_ztex_pal, 256, kZeusPalRows, VK_FORMAT_B8G8R8A8_UNORM, u, err) ||
		    !make_image(m_ztex_blit, 512, 512, VK_FORMAT_B8G8R8A8_UNORM, u, err))
		{ std::fprintf(stderr, "zeus images: %s\n", err.c_str()); return false; }
		begin_cb();
		for (Img *im : {&m_ztex_wave, &m_ztex_pal, &m_ztex_blit})
			barrier(im->img, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT,
			        VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, 0, VK_ACCESS_SHADER_READ_BIT);
		VkDescriptorSetLayout layouts[2] = {m_dsl, m_dsl};
		VkDescriptorSet sets[2];
		VkDescriptorSetAllocateInfo ai{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};
		ai.descriptorPool = m_dpool; ai.descriptorSetCount = 2; ai.pSetLayouts = layouts;
		if (vkAllocateDescriptorSets(m_dev, &ai, sets) != VK_SUCCESS) { std::fprintf(stderr, "zeus descriptor sets\n"); return false; }
		m_set_zeus = sets[0]; m_set_zblit = sets[1];
		write_set(m_set_zeus, m_ztex_wave.view, m_samp_nearest, m_ztex_pal.view, m_samp_nearest);
		write_set(m_set_zblit, m_ztex_blit.view, m_samp_nearest, m_ztex_pal.view, m_samp_nearest);
		VkShaderModule zv = make_module(spv_zeus_vert, sizeof(spv_zeus_vert)), zf = make_module(spv_zeus_frag, sizeof(spv_zeus_frag));
		VkShaderModule rv = make_module(spv_rect_vert, sizeof(spv_rect_vert)), pf = make_module(spv_present_frag, sizeof(spv_present_frag));
		bool ok = make_pipeline(m_pipe_zblit, m_rp_page, rv, pf, false, err);
		for (int k = 0; k < 4 && ok; k++) ok = make_zeus_pipeline(m_pipe_zeus[k], zv, zf, (k & 1) != 0, (k & 2) != 0, err);
		for (VkShaderModule m : {zv, zf, rv, pf}) vkDestroyShaderModule(m_dev, m, nullptr);
		if (!ok) { std::fprintf(stderr, "zeus pipelines: %s\n", err.c_str()); m_pipe_zeus[0] = VK_NULL_HANDLE; }
		return ok;
	}

	// triangles with GpuZeusVert corners; the depth test (LEQUAL) and the depth write as the polygon wants them; the blend
	// ONE, SRC1_COLOR: the fragment shader gives the picture's factor as its second colour
	bool make_zeus_pipeline(VkPipeline &out, VkShaderModule vs, VkShaderModule fs, bool test, bool write, std::string &err)
	{
		VkPipelineShaderStageCreateInfo st[2]{};
		st[0] = {VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, nullptr, 0, VK_SHADER_STAGE_VERTEX_BIT, vs, "main", nullptr};
		st[1] = {VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, nullptr, 0, VK_SHADER_STAGE_FRAGMENT_BIT, fs, "main", nullptr};
		VkVertexInputBindingDescription bind{0, sizeof(GpuZeusVert), VK_VERTEX_INPUT_RATE_VERTEX};
		VkVertexInputAttributeDescription at[5] = {{0, 0, VK_FORMAT_R32G32B32A32_SFLOAT, 0}, {1, 0, VK_FORMAT_R32G32_SFLOAT, 16},
		                                           {2, 0, VK_FORMAT_R32G32B32A32_UINT, 24}, {3, 0, VK_FORMAT_R32G32B32A32_UINT, 40}, {4, 0, VK_FORMAT_R32G32_UINT, 56}};
		VkPipelineVertexInputStateCreateInfo vi{VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO};
		vi.vertexBindingDescriptionCount = 1; vi.pVertexBindingDescriptions = &bind; vi.vertexAttributeDescriptionCount = 5; vi.pVertexAttributeDescriptions = at;
		VkPipelineInputAssemblyStateCreateInfo ia{VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO};
		ia.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
		VkPipelineViewportStateCreateInfo vp{VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO};
		vp.viewportCount = 1; vp.scissorCount = 1;
		VkPipelineRasterizationStateCreateInfo rs{VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO};
		rs.polygonMode = VK_POLYGON_MODE_FILL; rs.cullMode = VK_CULL_MODE_NONE; rs.frontFace = VK_FRONT_FACE_COUNTER_CLOCKWISE; rs.lineWidth = 1.0f;
		VkPipelineMultisampleStateCreateInfo ms{VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO};
		ms.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;
		VkPipelineColorBlendAttachmentState cba{};
		cba.colorWriteMask = VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT | VK_COLOR_COMPONENT_B_BIT | VK_COLOR_COMPONENT_A_BIT;
		cba.blendEnable = VK_TRUE;
		cba.srcColorBlendFactor = VK_BLEND_FACTOR_ONE; cba.dstColorBlendFactor = VK_BLEND_FACTOR_SRC1_COLOR; cba.colorBlendOp = VK_BLEND_OP_ADD;
		cba.srcAlphaBlendFactor = VK_BLEND_FACTOR_ONE; cba.dstAlphaBlendFactor = VK_BLEND_FACTOR_SRC1_ALPHA; cba.alphaBlendOp = VK_BLEND_OP_ADD;
		VkPipelineDepthStencilStateCreateInfo dss{VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO};
		dss.depthTestEnable = VK_TRUE;
		dss.depthWriteEnable = write ? VK_TRUE : VK_FALSE;
		dss.depthCompareOp = test ? VK_COMPARE_OP_LESS_OR_EQUAL : VK_COMPARE_OP_ALWAYS;
		VkPipelineColorBlendStateCreateInfo cb{VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO};
		cb.attachmentCount = 1; cb.pAttachments = &cba;
		VkDynamicState dyn[2] = {VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR};
		VkPipelineDynamicStateCreateInfo ds{VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO};
		ds.dynamicStateCount = 2; ds.pDynamicStates = dyn;
		VkGraphicsPipelineCreateInfo gp{VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO};
		gp.stageCount = 2; gp.pStages = st; gp.pVertexInputState = &vi; gp.pInputAssemblyState = &ia;
		gp.pViewportState = &vp; gp.pRasterizationState = &rs; gp.pMultisampleState = &ms; gp.pColorBlendState = &cb;
		gp.pDepthStencilState = &dss; gp.pDynamicState = &ds; gp.layout = m_pl; gp.renderPass = m_rp_page;
		VKCHECK(vkCreateGraphicsPipelines(m_dev, VK_NULL_HANDLE, 1, &gp, nullptr, &out), "vkCreateGraphicsPipelines(zeus)");
		return true;
	}

	void zeus_waveram(const uint32_t *wave, uint32_t first, uint32_t words) override
	{
		if (!zeus_resources() || !words) return;
		const uint32_t r0 = first >> 11, r1 = std::min<uint32_t>((first + words - 1) >> 11, 2047);
		CallPhase ph("zeus waveram", 0, (long long)(r1 - r0 + 1) * 8192);
		for (uint32_t r = r0; r <= r1; r += 256)   // (1/8 of it at a time: the staging buffer)
		{
			const uint32_t n = std::min<uint32_t>(256, r1 - r + 1);
			copy_rows_to_image(m_ztex_wave, wave + size_t(r) * 2048, 2048 * 4, 2048, int(r), int(n));
		}
	}

	void zeus_palette(int row, const uint32_t *rgb) override
	{
		if (!zeus_resources()) return;
		copy_rows_to_image(m_ztex_pal, rgb, 256 * 4, 256, row, 1);
	}

	void zeus_draw(int page, const GpuZeusBatch &b, const GpuZeusVert *v, int count) override
	{
		if (count <= 0 || !zeus_resources()) return;
		CallPhase ph("zeus polygons", page, (long long)count * (long long)sizeof(GpuZeusVert));
		begin_cb();
		m_page_cropped[pidx(page)] = false;
		const int s = m_opt.scale;
		const VkRect2D sc{{b.clip_x0 * s, b.clip_y0 * s}, {uint32_t((b.clip_x1 - b.clip_x0 + 1) * s), uint32_t((b.clip_y1 - b.clip_y0 + 1) * s)}};
		const VkPipeline pipe = m_pipe_zeus[(b.depth_test ? 1 : 0) | (b.depth_write ? 2 : 0)];
		const size_t stride = sizeof(GpuZeusVert);
		for (int done = 0; done < count;)
		{
			size_t room = (m_inst_end - m_instbuf_off) / stride / 3 * 3;
			if (room < 768) { CallPhase full("inst-full"); submit_wait(); begin_cb(); continue; }
			const int n = int(std::min<size_t>(size_t(count - done), room));
			Params p{{page_w_px(), 512.0f, 0, 0}, {0, 0, 0, 0}, {0, 0, 0, 0}};
			uint32_t dyn = write_params(p);
			if (m_instbuf_off + size_t(n) * stride > m_inst_end) continue;
			std::memcpy(m_instbuf.map + m_instbuf_off, v + done, size_t(n) * stride);
			begin_page_pass(page, &sc);
			vkCmdBindPipeline(m_cb, VK_PIPELINE_BIND_POINT_GRAPHICS, pipe);
			vkCmdBindDescriptorSets(m_cb, VK_PIPELINE_BIND_POINT_GRAPHICS, m_pl, 0, 1, &m_set_zeus, 1, &dyn);
			VkDeviceSize off = m_instbuf_off;
			vkCmdBindVertexBuffers(m_cb, 0, 1, &m_instbuf.buf, &off);
			vkCmdDraw(m_cb, uint32_t(n), 1, 0, 0);
			end_page_pass();
			m_instbuf_off += size_t(n) * stride;
			done += n;
		}
	}

	void zeus_clear(int page, int row0, int row1, uint32_t rgb, int32_t depth) override
	{
		row0 = std::clamp(row0, 0, 512); row1 = std::clamp(row1, 0, 512);
		if (row1 <= row0) return;
		CallPhase ph("zeus clear", page);
		begin_cb();
		const int s = m_opt.scale;
		begin_page_pass(page);
		VkClearAttachment ca[2]{};
		ca[0].aspectMask = VK_IMAGE_ASPECT_COLOR_BIT; ca[0].colorAttachment = 0;
		ca[0].clearValue.color = {{float((rgb >> 16) & 255) / 255.0f, float((rgb >> 8) & 255) / 255.0f, float(rgb & 255) / 255.0f, 1.0f}};
		ca[1].aspectMask = VK_IMAGE_ASPECT_DEPTH_BIT;
		ca[1].clearValue.depthStencil = {float(double(std::clamp(depth, 0, 0xffffff)) / 16777216.0), 0};
		VkClearRect cr{{{0, row0 * s}, {uint32_t(page_w()), uint32_t((row1 - row0) * s)}}, 0, 1};
		vkCmdClearAttachments(m_cb, 2, ca, 1, &cr);
		end_page_pass();
	}

	void zeus_blit(int page, const uint32_t *rgb, int stride, int w, int h) override
	{
		if (!zeus_resources()) return;
		w = std::clamp(w, 1, 512); h = std::clamp(h, 1, 512);
		CallPhase ph("zeus blit", page);
		m_zblit_rows.resize(size_t(512) * h);
		for (int y = 0; y < h; y++) std::memcpy(&m_zblit_rows[size_t(y) * 512], rgb + size_t(y) * stride, size_t(w) * 4);
		copy_rows_to_image(m_ztex_blit, m_zblit_rows.data(), 512 * 4, 512, 0, h);
		m_page_cropped[pidx(page)] = false;
		// the picture over the 4:3 part of the page, its own pixels (look 0: as it is)
		const float px = page_w_px(), m = float(m_opt.wide_margin);
		draw_rect_pass(page, m_pipe_zblit, m_set_zblit, Params{{m / px * 2 - 1, -1.0f, (m + float(w)) / px * 2 - 1, float(h) / 512.0f * 2 - 1},
		                                                      {0, 0, float(w) / 512.0f, float(h) / 512.0f}, {0, 0, 0, 0}});
	}

	// ---- California Speed's Voodoo 1 (video_backend.h, src/video/voodoo_gpu.cpp), as gl_backend.cpp draws it: pages of its
	// own (one per colour buffer, one depth buffer for all), kVoodooFrag over the triangles in a storage buffer (the
	// instance buffer's room), a pipeline per blend / depth / write-mask state
	bool voodoo_supported() const override { return m_has_dual; }

	bool voodoo_resources()
	{
		if (m_vd_ready) return m_vd_pipe_blit != VK_NULL_HANDLE;
		m_vd_ready = true;
		if (!m_has_dual) return false;
		std::string err;
		if (!voodoo_render_pass()) return false;
		const VkImageUsageFlags u = VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT;
		if (!make_image(m_vd_ram, 1024, 4096, VK_FORMAT_R32_UINT, u, err) || !make_image(m_vd_lut, 256, kVoodooLutRows, VK_FORMAT_B8G8R8A8_UNORM, u, err) ||
		    !make_image(m_vd_blit, 512, 512, VK_FORMAT_B8G8R8A8_UNORM, u, err))
		{ std::fprintf(stderr, "voodoo images: %s\n", err.c_str()); return false; }
		begin_cb();
		for (Img *im : {&m_vd_ram, &m_vd_lut, &m_vd_blit})
			barrier(im->img, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT,
			        VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, 0, VK_ACCESS_SHADER_READ_BIT);
		// the descriptors: the three textures, the parameters, the triangles and their textures, the page drawn to
		VkDescriptorSetLayoutBinding b[7 + kReplSets - 1]{};
		for (uint32_t i = 0; i < 3; i++) b[i] = {i, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr};
		b[3] = {3, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC, 1, VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, nullptr};
		b[4] = {4, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER_DYNAMIC, 1, VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, nullptr};
		b[5] = {5, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER_DYNAMIC, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr};
		b[6] = {6, VK_DESCRIPTOR_TYPE_INPUT_ATTACHMENT, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr};
		VkDescriptorSetLayoutCreateInfo li{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
		for (uint32_t i = 7; i < 6u + kReplSets; i++) b[i] = {i, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr};   // the further arrays of replacements
		li.bindingCount = 6 + kReplSets; li.pBindings = b;
		if (vkCreateDescriptorSetLayout(m_dev, &li, nullptr, &m_vd_dsl) != VK_SUCCESS) return false;
		VkPipelineLayoutCreateInfo pli{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
		pli.setLayoutCount = 1; pli.pSetLayouts = &m_vd_dsl;
		if (vkCreatePipelineLayout(m_dev, &pli, nullptr, &m_vd_pl) != VK_SUCCESS) return false;
		VkDescriptorPoolSize ps[4] = {{VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, (2 + kReplSets) * kVdSets}, {VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC, kVdSets},
		                              {VK_DESCRIPTOR_TYPE_STORAGE_BUFFER_DYNAMIC, 2 * kVdSets}, {VK_DESCRIPTOR_TYPE_INPUT_ATTACHMENT, kVdSets}};
		VkDescriptorPoolCreateInfo pi{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};
		pi.maxSets = kVdSets; pi.poolSizeCount = 4; pi.pPoolSizes = ps;
		if (vkCreateDescriptorPool(m_dev, &pi, nullptr, &m_vd_pool) != VK_SUCCESS) return false;
		VkDescriptorSetLayout layouts[kVdSets];
		for (VkDescriptorSetLayout &l : layouts) l = m_vd_dsl;
		VkDescriptorSet sets[kVdSets];
		VkDescriptorSetAllocateInfo ai{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};
		ai.descriptorPool = m_vd_pool; ai.descriptorSetCount = kVdSets; ai.pSetLayouts = layouts;
		if (vkAllocateDescriptorSets(m_dev, &ai, sets) != VK_SUCCESS) { std::fprintf(stderr, "voodoo descriptor sets\n"); return false; }
		for (int i = 0; i < 4; i++) m_vd_set_draw[i] = sets[i];
		m_vd_set_blit = sets[4];
		for (int i = 0; i < 3; i++) m_vd_set_latch[i] = sets[5 + i];
		if (!voodoo_pages(err)) { std::fprintf(stderr, "voodoo pages: %s\n", err.c_str()); return false; }
		m_vd_vs = make_module(spv_voodoo_vert, sizeof(spv_voodoo_vert));
		m_vd_fs = make_module(spv_voodoo_frag, sizeof(spv_voodoo_frag));
		VkShaderModule rv = make_module(spv_rect_vert, sizeof(spv_rect_vert)), bf = make_module(spv_voodoo_blit_frag, sizeof(spv_voodoo_blit_frag));
		VkShaderModule lf = make_module(spv_voodoo_latch_frag, sizeof(spv_voodoo_latch_frag));
		const bool ok = voodoo_pipeline(m_vd_pipe_blit, rv, bf, nullptr, err) && voodoo_pipeline(m_vd_pipe_latch, rv, lf, nullptr, err);
		for (VkShaderModule m : {rv, bf, lf}) vkDestroyShaderModule(m_dev, m, nullptr);
		if (!ok) { std::fprintf(stderr, "voodoo pipelines: %s\n", err.c_str()); m_vd_pipe_blit = VK_NULL_HANDLE; }
		if (ok) voodoo_make_general();
		return ok;
	}

	void voodoo_write_sets()
	{
		const VkDescriptorBufferInfo ubo{m_ubo.buf, 0, sizeof(Params)};
		const VkDescriptorBufferInfo tri{m_instbuf.buf, 0, kVdRange}, tex{m_instbuf.buf, 0, kVdRange};
		// (binding 6: the page the set's draws go to, as the subpass's input attachment; the blit's and the latch's
		// shaders do not read it. Binding 0 of a latch's set: a page, in the general layout)
		auto write = [&](VkDescriptorSet set, VkImageView v0, VkImageView page) {
			const VkDescriptorImageInfo i0{m_samp_nearest, v0, v0 == m_vd_ram.view || v0 == m_vd_blit.view ? VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL : VK_IMAGE_LAYOUT_GENERAL};
			const VkDescriptorImageInfo i1{m_samp_nearest, m_vd_lut.view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
			const VkDescriptorImageInfo i2{m_samp_rep, m_repl.view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
			const VkDescriptorImageInfo i6{VK_NULL_HANDLE, page, VK_IMAGE_LAYOUT_GENERAL};
			VkDescriptorImageInfo more[kReplSets - 1];
			for (int i = 0; i < kReplSets - 1; i++) more[i] = {m_samp_rep, m_repl_more[i].img.view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
			VkWriteDescriptorSet w[6 + kReplSets]{};
			for (int i = 0; i < 6 + kReplSets; i++) { w[i].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET; w[i].dstSet = set; w[i].dstBinding = uint32_t(i); w[i].descriptorCount = 1; }
			w[0].descriptorType = w[1].descriptorType = w[2].descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
			w[0].pImageInfo = &i0; w[1].pImageInfo = &i1; w[2].pImageInfo = &i2;
			w[3].descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC; w[3].pBufferInfo = &ubo;
			w[4].descriptorType = w[5].descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER_DYNAMIC;
			w[4].pBufferInfo = &tri; w[5].pBufferInfo = &tex;
			w[6].descriptorType = VK_DESCRIPTOR_TYPE_INPUT_ATTACHMENT; w[6].pImageInfo = &i6;
			for (int i = 7; i < 6 + kReplSets; i++) { w[i].descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER; w[i].pImageInfo = &more[i - 7]; }
			vkUpdateDescriptorSets(m_dev, 6 + kReplSets, w, 0, nullptr);
		};
		for (int i = 0; i < 4; i++) write(m_vd_set_draw[i], m_vd_ram.view, m_vd_page[i].view);
		write(m_vd_set_blit, m_vd_blit.view, m_vd_page[0].view);
		for (int i = 0; i < 3; i++) write(m_vd_set_latch[i], m_vd_page[i].view, m_vd_page[3].view);
	}

	// the pages (3 colour buffers, the picture through the gamma table; one depth buffer), made again when the size
	// changes. The colour pages stay in the general layout: drawn to, read by a blended draw as its input attachment,
	// sampled by the latch and copied from
	bool voodoo_pages(std::string &err)
	{
		const int pw = page_w(), ph = page_h();
		if (m_vd_w == pw && m_vd_h == ph) return true;
		if (m_vd_w) vkDeviceWaitIdle(m_dev);
		voodoo_destroy_pages();
		for (int i = 0; i < 4; i++)
			if (!make_image(m_vd_page[i], pw, ph, VK_FORMAT_R8G8B8A8_UNORM,
			                VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_INPUT_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT |
			                VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT, err))
				return false;
		if (!make_image(m_vd_depth, pw, ph, kDepthFormat, VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT, err, VK_IMAGE_ASPECT_DEPTH_BIT))
			return false;
		for (int i = 0; i < 4; i++)
		{
			VkImageView att[2] = {m_vd_page[i].view, m_vd_depth.view};
			VkFramebufferCreateInfo fi{VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO};
			fi.renderPass = m_rp_vd; fi.attachmentCount = 2; fi.pAttachments = att;
			fi.width = uint32_t(pw); fi.height = uint32_t(ph); fi.layers = 1;
			VKCHECK(vkCreateFramebuffer(m_dev, &fi, nullptr, &m_vd_fb[i]), "framebuffer (voodoo)");
		}
		begin_cb();
		const VkImageSubresourceRange rg{VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1}, rd{VK_IMAGE_ASPECT_DEPTH_BIT, 0, 1, 0, 1};
		for (int i = 0; i < 4; i++)
		{
			barrier(m_vd_page[i].img, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_GENERAL, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT,
			        VK_PIPELINE_STAGE_TRANSFER_BIT, 0, VK_ACCESS_TRANSFER_WRITE_BIT);
			const VkClearColorValue cc{{0, 0, 0, 1}};
			vkCmdClearColorImage(m_cb, m_vd_page[i].img, VK_IMAGE_LAYOUT_GENERAL, &cc, 1, &rg);
			barrier(m_vd_page[i].img, VK_IMAGE_LAYOUT_GENERAL, VK_IMAGE_LAYOUT_GENERAL, VK_PIPELINE_STAGE_TRANSFER_BIT,
			        VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT | VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT, VK_ACCESS_TRANSFER_WRITE_BIT,
			        VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_INPUT_ATTACHMENT_READ_BIT | VK_ACCESS_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT);
		}
		barrier(m_vd_depth.img, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT,
		        VK_PIPELINE_STAGE_TRANSFER_BIT, 0, VK_ACCESS_TRANSFER_WRITE_BIT, VK_IMAGE_ASPECT_DEPTH_BIT);
		const VkClearDepthStencilValue cd{0.0f, 0};
		vkCmdClearDepthStencilImage(m_cb, m_vd_depth.img, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, &cd, 1, &rd);
		barrier(m_vd_depth.img, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL, VK_PIPELINE_STAGE_TRANSFER_BIT,
		        VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT, VK_ACCESS_TRANSFER_WRITE_BIT,
		        VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_READ_BIT | VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT, VK_IMAGE_ASPECT_DEPTH_BIT);
		m_vd_w = pw; m_vd_h = ph;
		if (m_vd_set_draw[0] != VK_NULL_HANDLE) voodoo_write_sets();
		return true;
	}

	void voodoo_destroy_pages()
	{
		for (int i = 0; i < 4; i++)
		{
			if (m_vd_fb[i]) { vkDestroyFramebuffer(m_dev, m_vd_fb[i], nullptr); m_vd_fb[i] = VK_NULL_HANDLE; }
			destroy_img(m_vd_page[i]);
		}
		destroy_img(m_vd_depth);
		m_vd_w = m_vd_h = 0;
	}

	void voodoo_destroy()
	{
		if (m_vd_maker)
		{
			{ std::lock_guard<std::mutex> l(m_vd_maker->mx); m_vd_maker->quit = true; }
			m_vd_maker->cv.notify_one();
			m_vd_maker->th.join();
			voodoo_take_pipelines();
			for (auto &p : m_vd_maker->made_any) vkDestroyPipeline(m_dev, p.second, nullptr);
			m_vd_maker.reset();
		}
		for (auto &k : m_vd_states)
			for (auto &p : k.second) if (p.second->pipe) vkDestroyPipeline(m_dev, p.second->pipe, nullptr);
		m_vd_states.clear();
		m_vd_last = nullptr;
		m_vd_state_count = 0;
		voodoo_destroy_pages();
		for (Img *i : {&m_vd_ram, &m_vd_lut, &m_vd_blit}) destroy_img(*i);
		for (auto &p : m_vd_pipes) vkDestroyPipeline(m_dev, p.second, nullptr);
		m_vd_pipes.clear();
		for (VkPipeline p : {m_vd_pipe_blit, m_vd_pipe_latch}) if (p) vkDestroyPipeline(m_dev, p, nullptr);
		for (VkShaderModule m : {m_vd_vs, m_vd_fs}) if (m) vkDestroyShaderModule(m_dev, m, nullptr);
		if (m_vd_pool) vkDestroyDescriptorPool(m_dev, m_vd_pool, nullptr);
		if (m_vd_pl) vkDestroyPipelineLayout(m_dev, m_vd_pl, nullptr);
		if (m_vd_dsl) vkDestroyDescriptorSetLayout(m_dev, m_vd_dsl, nullptr);
		if (m_rp_vd) vkDestroyRenderPass(m_dev, m_rp_vd, nullptr);
	}

	// the pass on a Voodoo page: as the other pages' (m_rp_page), with the colour page also the subpass's input
	// attachment (a blended draw reads the pixel it writes: kVoodooFrag's u_dst; the triangles of one draw do not
	// overlap) and the layout general throughout. Each draw is a pass of its own: the dependency into the pass makes
	// the previous draws' writes visible to the reads.
	bool voodoo_render_pass()
	{
		VkAttachmentDescription pa[2]{};
		pa[0].format = VK_FORMAT_R8G8B8A8_UNORM; pa[0].samples = VK_SAMPLE_COUNT_1_BIT;
		pa[0].loadOp = VK_ATTACHMENT_LOAD_OP_LOAD; pa[0].storeOp = VK_ATTACHMENT_STORE_OP_STORE;
		pa[0].stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE; pa[0].stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
		pa[0].initialLayout = pa[0].finalLayout = VK_IMAGE_LAYOUT_GENERAL;
		pa[1] = pa[0];
		pa[1].format = kDepthFormat;
		pa[1].initialLayout = pa[1].finalLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;
		const VkAttachmentReference ref{0, VK_IMAGE_LAYOUT_GENERAL}, in{0, VK_IMAGE_LAYOUT_GENERAL};
		const VkAttachmentReference dref{1, VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL};
		VkSubpassDescription sp{};
		sp.pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS; sp.colorAttachmentCount = 1; sp.pColorAttachments = &ref;
		sp.inputAttachmentCount = 1; sp.pInputAttachments = &in; sp.pDepthStencilAttachment = &dref;
		const VkPipelineStageFlags depth_st = VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT;
		const VkAccessFlags depth_ac = VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_READ_BIT | VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;
		const VkAccessFlags colour_ac = VK_ACCESS_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT | VK_ACCESS_INPUT_ATTACHMENT_READ_BIT;
		VkSubpassDependency deps[2]{};
		deps[0].srcSubpass = VK_SUBPASS_EXTERNAL; deps[0].dstSubpass = 0;
		deps[0].srcStageMask = VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT | VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT | VK_PIPELINE_STAGE_TRANSFER_BIT | depth_st;
		deps[0].dstStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT | VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT | depth_st;
		deps[0].srcAccessMask = VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_INPUT_ATTACHMENT_READ_BIT | VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT |
		                        VK_ACCESS_TRANSFER_READ_BIT | VK_ACCESS_TRANSFER_WRITE_BIT | depth_ac;
		deps[0].dstAccessMask = colour_ac | VK_ACCESS_SHADER_READ_BIT | depth_ac;
		deps[1].srcSubpass = 0; deps[1].dstSubpass = VK_SUBPASS_EXTERNAL;
		deps[1].srcStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT | VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT | depth_st;
		deps[1].dstStageMask = VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT | VK_PIPELINE_STAGE_TRANSFER_BIT | VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT | depth_st;
		deps[1].srcAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT | VK_ACCESS_INPUT_ATTACHMENT_READ_BIT | depth_ac;
		deps[1].dstAccessMask = VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_TRANSFER_READ_BIT | VK_ACCESS_TRANSFER_WRITE_BIT | colour_ac | depth_ac;
		VkRenderPassCreateInfo rp{VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO};
		rp.attachmentCount = 2; rp.pAttachments = pa; rp.subpassCount = 1; rp.pSubpasses = &sp;
		rp.dependencyCount = 2; rp.pDependencies = deps;
		if (vkCreateRenderPass(m_dev, &rp, nullptr, &m_rp_vd) != VK_SUCCESS) { std::fprintf(stderr, "render pass (voodoo)\n"); return false; }
		return true;
	}

	// a pipeline on the Voodoo's pages: with a batch's state the triangles (kVoodooVert / kVoodooFrag), without one a
	// rectangle (kRectVert) drawn over what is there
	bool voodoo_pipeline(VkPipeline &out, VkShaderModule vs, VkShaderModule fs, const GpuVoodooBatch *b, std::string &err, const GpuVoodooState *state = nullptr)
	{
		VkPipelineShaderStageCreateInfo st[2]{};
		st[0] = {VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, nullptr, 0, VK_SHADER_STAGE_VERTEX_BIT, vs, "main", nullptr};
		st[1] = {VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, nullptr, 0, VK_SHADER_STAGE_FRAGMENT_BIT, fs, "main", nullptr};
		uint32_t consts[8] = {1};   // (kVoodooFrag's SP_ constants)
		VkSpecializationMapEntry entries[8];
		for (uint32_t i = 0; i < 8; i++) entries[i] = {i, i * 4, 4};
		const VkSpecializationInfo si{8, entries, sizeof(consts), consts};
		if (state) { std::memcpy(consts + 1, state->v, sizeof(state->v)); st[1].pSpecializationInfo = &si; }
		VkPipelineVertexInputStateCreateInfo vi{VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO};
		VkPipelineInputAssemblyStateCreateInfo ia{VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO};
		ia.topology = b ? VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST : VK_PRIMITIVE_TOPOLOGY_TRIANGLE_STRIP;
		VkPipelineViewportStateCreateInfo vp{VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO};
		vp.viewportCount = 1; vp.scissorCount = 1;
		VkPipelineRasterizationStateCreateInfo rs{VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO};
		rs.polygonMode = VK_POLYGON_MODE_FILL; rs.cullMode = VK_CULL_MODE_NONE; rs.frontFace = VK_FRONT_FACE_COUNTER_CLOCKWISE; rs.lineWidth = 1.0f;
		VkPipelineMultisampleStateCreateInfo ms{VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO};
		ms.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;
		VkPipelineColorBlendAttachmentState cba{};
		VkPipelineDepthStencilStateCreateInfo dss{VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO};
		cba.colorWriteMask = VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT | VK_COLOR_COMPONENT_B_BIT | VK_COLOR_COMPONENT_A_BIT;
		if (b)
		{
			cba.colorWriteMask = (b->rgb_write ? VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT | VK_COLOR_COMPONENT_B_BIT : 0) |
			                     (b->alpha_write ? VK_COLOR_COMPONENT_A_BIT : 0);
			// (a blended batch is blended by the shader, from the page as its input attachment; mix: by the card)
			if (b->mix)
			{
				cba.blendEnable = VK_TRUE;
				cba.srcColorBlendFactor = VK_BLEND_FACTOR_ONE; cba.dstColorBlendFactor = VK_BLEND_FACTOR_SRC_ALPHA; cba.colorBlendOp = VK_BLEND_OP_ADD;
				cba.srcAlphaBlendFactor = VK_BLEND_FACTOR_ONE; cba.dstAlphaBlendFactor = VK_BLEND_FACTOR_ZERO; cba.alphaBlendOp = VK_BLEND_OP_ADD;
			}
			dss.depthTestEnable = VK_TRUE;
			dss.depthWriteEnable = b->depth_write ? VK_TRUE : VK_FALSE;
			dss.depthCompareOp = VkCompareOp(b->depth_func & 7);   // (the Voodoo's order is Vulkan's: never, less, equal ... always)
		}
		VkPipelineColorBlendStateCreateInfo cb{VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO};
		cb.attachmentCount = 1; cb.pAttachments = &cba;
		VkDynamicState dyn[2] = {VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR};
		VkPipelineDynamicStateCreateInfo ds{VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO};
		ds.dynamicStateCount = 2; ds.pDynamicStates = dyn;
		VkGraphicsPipelineCreateInfo gp{VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO};
		gp.stageCount = 2; gp.pStages = st; gp.pVertexInputState = &vi; gp.pInputAssemblyState = &ia;
		gp.pViewportState = &vp; gp.pRasterizationState = &rs; gp.pMultisampleState = &ms; gp.pColorBlendState = &cb;
		gp.pDepthStencilState = &dss; gp.pDynamicState = &ds; gp.layout = m_vd_pl; gp.renderPass = m_rp_vd;
		VKCHECK(vkCreateGraphicsPipelines(m_dev, VK_NULL_HANDLE, 1, &gp, nullptr, &out), "vkCreateGraphicsPipelines(voodoo)");
		return true;
	}

	// The pipeline for the triangles of one state: made on a thread of its own (it takes the driver some milliseconds to
	// a tenth of a second); until it is there, `any` draws them - the same picture, slower. (CRUISN_VOODOO_ANY: tests, always `any`)
	struct VdState { VkPipeline pipe = VK_NULL_HANDLE; GpuVoodooBatch b; GpuVoodooState s; };
	struct VdMaker
	{
		std::mutex mx;
		std::condition_variable cv;
		std::deque<VdState *> todo;
		std::vector<std::pair<VdState *, VkPipeline>> made;
		std::deque<GpuVoodooBatch> todo_any;                    // the pipelines for any triangle (voodoo_make_general), made before the others...
		std::unordered_map<uint64_t, VkPipeline> made_any;      // ...finished and not yet taken...
		uint64_t making_any = ~0ull;                            // ...and the one in work: its key (cv_any: it is finished)
		std::condition_variable cv_any;
		bool quit = false;
		std::thread th;
	};
	void voodoo_start_maker()
	{
		if (!m_vd_maker) { m_vd_maker = std::make_unique<VdMaker>(); m_vd_maker->th = std::thread([this] { voodoo_make_pipelines(); }); }
	}

	// what of a batch's state is the pipeline's
	static uint64_t voodoo_key(const GpuVoodooBatch &b)
	{
		return uint64_t(b.depth_func & 7) | uint64_t(b.depth_write) << 3 | uint64_t(b.rgb_write) << 4 | uint64_t(b.alpha_write) << 5 | uint64_t(b.mix) << 6;
	}

	// The pipelines for any triangle are made at the start, on the maker's thread: each takes the driver a tenth of a second,
	// and the game stood that long when a state was first drawn. The states are those the four games draw with.
	void voodoo_make_general()
	{
		voodoo_start_maker();
		{
			std::lock_guard<std::mutex> l(m_vd_maker->mx);
			for (int func : {7, 3, 1})
				for (int k = 0; k < 4; k++)
				{
					GpuVoodooBatch b;
					b.depth_func = func; b.depth_write = (k & 1) != 0; b.mix = (k & 2) != 0;
					m_vd_maker->todo_any.push_back(b);
				}
		}
		m_vd_maker->cv.notify_one();
	}

	VkPipeline voodoo_general_pipeline(uint64_t key, const GpuVoodooBatch &b)
	{
		VkPipeline &pipe = m_vd_pipes[key];
		if (pipe) return pipe;
		{
			std::unique_lock<std::mutex> l(m_vd_maker->mx);
			auto &todo = m_vd_maker->todo_any;
			todo.erase(std::remove_if(todo.begin(), todo.end(), [&](const GpuVoodooBatch &o) { return voodoo_key(o) == key; }), todo.end());
			m_vd_maker->cv_any.wait(l, [&] { return m_vd_maker->making_any != key; });
			const auto it = m_vd_maker->made_any.find(key);
			if (it != m_vd_maker->made_any.end()) { pipe = it->second; m_vd_maker->made_any.erase(it); return pipe; }
		}
		std::string err;
		if (!voodoo_pipeline(pipe, m_vd_vs, m_vd_fs, &b, err)) { std::fprintf(stderr, "voodoo pipeline: %s\n", err.c_str()); pipe = VK_NULL_HANDLE; }
		return pipe;
	}

	VkPipeline voodoo_state_pipeline(uint64_t key, const GpuVoodooBatch &b, const GpuVoodooState &s, VkPipeline any)
	{
		if (m_vd_last && m_vd_last_key == key && m_vd_last->s == s) return m_vd_last->pipe ? m_vd_last->pipe : any;
		static const bool off = std::getenv("CRUISN_VOODOO_ANY") != nullptr;
		auto &of_key = m_vd_states[key];
		auto it = of_key.find(s);
		if (it == of_key.end())
		{
			if (off || m_vd_state_count >= kVdMaxStates) return any;
			m_vd_state_count++;
			it = of_key.emplace(s, std::make_unique<VdState>()).first;
			it->second->b = b; it->second->s = s;
			voodoo_start_maker();
			{ std::lock_guard<std::mutex> l(m_vd_maker->mx); m_vd_maker->todo.push_back(it->second.get()); }
			m_vd_maker->cv.notify_one();
		}
		m_vd_last = it->second.get();
		m_vd_last_key = key;
		return m_vd_last->pipe ? m_vd_last->pipe : any;
	}

	void voodoo_make_pipelines()
	{
#ifdef _WIN32
		SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
#endif
		VdMaker &m = *m_vd_maker;
		std::unique_lock<std::mutex> l(m.mx);
		for (;;)
		{
			m.cv.wait(l, [&] { return m.quit || !m.todo.empty() || !m.todo_any.empty(); });
			if (m.quit) return;
			if (!m.todo_any.empty())
			{
				const GpuVoodooBatch b = m.todo_any.front();
				m.todo_any.pop_front();
				const uint64_t key = m.making_any = voodoo_key(b);
				l.unlock();
				std::string err;
				VkPipeline p = VK_NULL_HANDLE;
				if (!voodoo_pipeline(p, m_vd_vs, m_vd_fs, &b, err)) p = VK_NULL_HANDLE;   // (made, and told, where it is used)
				l.lock();
				if (p) m.made_any[key] = p;
				m.making_any = ~0ull;
				m.cv_any.notify_all();
				continue;
			}
			VdState *s = m.todo.front();
			m.todo.pop_front();
			l.unlock();
			std::string err;
			VkPipeline p = VK_NULL_HANDLE;
			if (!voodoo_pipeline(p, m_vd_vs, m_vd_fs, &s->b, err, &s->s)) { std::fprintf(stderr, "voodoo pipeline of a state: %s\n", err.c_str()); p = VK_NULL_HANDLE; }
			l.lock();
			if (p) m.made.push_back({s, p});
		}
	}

	// (once a frame, on the game's thread: the pipelines the maker has finished are taken into use)
	void voodoo_take_pipelines()
	{
		if (!m_vd_maker) return;
		std::lock_guard<std::mutex> l(m_vd_maker->mx);
		for (auto &p : m_vd_maker->made) p.first->pipe = p.second;
		m_vd_maker->made.clear();
	}

	void voodoo_begin_pass(int fb, const VkRect2D *scissor = nullptr)
	{
		VkRenderPassBeginInfo rb{VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO};
		rb.renderPass = m_rp_vd;
		rb.framebuffer = m_vd_fb[std::clamp(fb, 0, 3)];
		rb.renderArea = {{0, 0}, {uint32_t(m_vd_w), uint32_t(m_vd_h)}};
		vkCmdBeginRenderPass(m_cb, &rb, VK_SUBPASS_CONTENTS_INLINE);
		const VkViewport vp{0, 0, float(m_vd_w), float(m_vd_h), 0, 1};
		const VkRect2D sc{{0, 0}, {uint32_t(m_vd_w), uint32_t(m_vd_h)}};
		vkCmdSetViewport(m_cb, 0, 1, &vp);
		vkCmdSetScissor(m_cb, 0, 1, scissor ? scissor : &sc);
	}

	bool voodoo_ready()
	{
		if (!voodoo_resources()) return false;
		std::string err;
		if (!voodoo_pages(err)) { std::fprintf(stderr, "voodoo pages: %s\n", err.c_str()); return false; }
		return true;
	}

	void voodoo_texram(int tmu, const uint8_t *ram, int first_row, int rows) override
	{
		if (!voodoo_resources() || rows <= 0) return;
		const int limit = (tmu & 1) ? 1024 : 4096;
		first_row = std::clamp(first_row, 0, limit);
		rows = std::min(rows, limit - first_row);
		CallPhase ph("voodoo texram", tmu, (long long)rows * 4096);
		for (int r = 0; r < rows; r += 256)   // (a quarter of a TMU at a time: the staging buffer)
		{
			const int n = std::min(256, rows - r);
			copy_rows_to_image(m_vd_ram, ram + size_t(first_row + r) * 4096, 4096, 1024, (tmu & 1) * 1024 + first_row + r, n);
		}
	}

	void voodoo_lut(int row, const uint32_t *argb) override
	{
		if (!voodoo_resources()) return;
		copy_rows_to_image(m_vd_lut, argb, 256 * 4, 256, std::clamp(row, 0, kVoodooLutRows - 1), 1);
	}

	void voodoo_draw(int page, const GpuVoodooBatch &b, const uint32_t *tris, int count, const uint32_t *tex, int tex_count) override
	{
		if (count <= 0 || !voodoo_ready()) return;
		CallPhase ph("voodoo triangles", page, (long long)count * kVoodooTriWords * 4);
		// the pipeline of this state (made at the start, else the first time it is used), for any triangle
		const uint64_t key = voodoo_key(b);
		const VkPipeline pipe = voodoo_general_pipeline(key, b);
		if (!pipe) return;
		begin_cb();
		const int s = m_opt.scale;   // (a blended batch reads the page it draws to: voodoo_render_pass)
		static const uint32_t none[kVoodooTexWords] = {};
		if (tex_count <= 0) { tex = none; tex_count = 1; }
		const size_t align = std::max<size_t>(m_limits.minStorageBufferOffsetAlignment, 64);
		const size_t tex_bytes = size_t(tex_count) * kVoodooTexWords * 4;
		const VkRect2D sc{{b.clip_x0 * s, b.clip_y0 * s}, {uint32_t((b.clip_x1 - b.clip_x0) * s), uint32_t((b.clip_y1 - b.clip_y0) * s)}};
		const Params p{{page_w_px(), 512.0f, float(s), float(m_opt.wide_margin)}, {s > 1 ? 255.0f : 0.0f, std::round(256.0f * std::log2(float(s))), 0, 0}, {0, 0, 0, 0}};
		for (int done = 0; done < count;)
		{
			// (each binding sees kVdRange bytes from its offset: both ranges must lie in this slot's part of the buffer)
			const uint32_t ubo = write_params(p);
			const size_t off = (m_instbuf_off + align - 1) / align * align;
			const size_t tri_bytes = size_t(std::min(count - done, kVdMaxTris)) * kVoodooTriWords * 4;
			const size_t tex_off = (off + tri_bytes + align - 1) / align * align;
			if (tex_bytes > kVdRange || tex_off + kVdRange > m_inst_end) { CallPhase full("inst-full"); submit_wait(); begin_cb(); continue; }
			const int n = int(tri_bytes / (kVoodooTriWords * 4));
			std::memcpy(m_instbuf.map + off, tris + size_t(done) * kVoodooTriWords, tri_bytes);
			std::memcpy(m_instbuf.map + tex_off, tex, tex_bytes);
			m_instbuf_off = tex_off + tex_bytes;
			const uint32_t dyn[3] = {ubo, uint32_t(off), uint32_t(tex_off)};
			voodoo_begin_pass(page, &sc);
			vkCmdBindDescriptorSets(m_cb, VK_PIPELINE_BIND_POINT_GRAPHICS, m_vd_pl, 0, 1, &m_vd_set_draw[std::clamp(page, 0, 3)], 3, dyn);
			// the triangles in their order, those that follow one another in the same state by the shader made for it
			const uint32_t *t = tris + size_t(done) * kVoodooTriWords;
			VkPipeline bound = VK_NULL_HANDLE;
			int from = 0;
			for (int i = 0; i < n; i++)
			{
				const VkPipeline p1 = voodoo_state_pipeline(key, b, GpuVoodooState(t + size_t(i) * kVoodooTriWords, tex), pipe);
				if (p1 == bound) continue;
				if (i > from) vkCmdDraw(m_cb, uint32_t(i - from) * 3, 1, uint32_t(from) * 3, 0);
				vkCmdBindPipeline(m_cb, VK_PIPELINE_BIND_POINT_GRAPHICS, p1);
				bound = p1;
				from = i;
			}
			vkCmdDraw(m_cb, uint32_t(n - from) * 3, 1, uint32_t(from) * 3, 0);
			vkCmdEndRenderPass(m_cb);
			done += n;
		}
	}

	void voodoo_clear(int page, int x0, int y0, int x1, int y1, int what, uint32_t argb, uint32_t depth) override
	{
		x0 = std::max(x0, 0); y0 = std::max(y0, 0);
		if (x1 <= x0 || y1 <= y0 || !(what & 7) || !voodoo_ready()) return;
		CallPhase ph("voodoo clear", page);
		begin_cb();
		const int s = m_opt.scale;
		x1 = std::min(x1 * s, m_vd_w) / s; y1 = std::min(y1 * s, m_vd_h) / s;
		if (x1 <= x0 || y1 <= y0) return;
		voodoo_begin_pass(page);
		// (the colour and the alpha are cleared together: California Speed has no alpha planes)
		VkClearAttachment ca[2]{};
		uint32_t n = 0;
		if (what & 3)
		{
			ca[n].aspectMask = VK_IMAGE_ASPECT_COLOR_BIT; ca[n].colorAttachment = 0;
			ca[n++].clearValue.color = {{float((argb >> 16) & 255) / 255.0f, float((argb >> 8) & 255) / 255.0f, float(argb & 255) / 255.0f, float(argb >> 24) / 255.0f}};
		}
		if (what & 4)
		{
			ca[n].aspectMask = VK_IMAGE_ASPECT_DEPTH_BIT;
			ca[n++].clearValue.depthStencil = {float(double(depth & 0xffff) / 65536.0), 0};
		}
		const VkClearRect cr{{{x0 * s, y0 * s}, {uint32_t((x1 - x0) * s), uint32_t((y1 - y0) * s)}}, 0, 1};
		vkCmdClearAttachments(m_cb, n, ca, 1, &cr);
		vkCmdEndRenderPass(m_cb);
	}

	void voodoo_blit(int page, const uint32_t *argb, int stride, int w, int h, int x) override
	{
		if (!voodoo_ready()) return;
		w = std::clamp(w, 1, 512); h = std::clamp(h, 1, 512);
		CallPhase ph("voodoo blit", page);
		m_vd_blit_rows.assign(size_t(512) * h, 0);
		for (int y = 0; y < h; y++) std::memcpy(&m_vd_blit_rows[size_t(y) * 512], argb + size_t(y) * stride, size_t(w) * 4);
		copy_rows_to_image(m_vd_blit, m_vd_blit_rows.data(), 512 * 4, 512, 0, h);
		const float px = page_w_px(), m = float(m_opt.wide_margin + x);
		const uint32_t dyn[3] = {write_params(Params{{m / px * 2 - 1, -1.0f, (m + float(w)) / px * 2 - 1, float(h) / 512.0f * 2 - 1},
		                                             {0, 0, float(w) / 512.0f, float(h) / 512.0f}, {0, 0, 0, 0}}), 0, 0};
		voodoo_begin_pass(page);
		vkCmdBindPipeline(m_cb, VK_PIPELINE_BIND_POINT_GRAPHICS, m_vd_pipe_blit);
		vkCmdBindDescriptorSets(m_cb, VK_PIPELINE_BIND_POINT_GRAPHICS, m_vd_pl, 0, 1, &m_vd_set_blit, 3, dyn);
		vkCmdDraw(m_cb, 4, 1, 0, 0);
		vkCmdEndRenderPass(m_cb);
	}

	void voodoo_latch(int page, int visible_rows, int lut_row, int black_margin) override
	{
		if (!voodoo_ready()) return;
		voodoo_take_pipelines();
		CallPhase ph("voodoo latch", page);
		begin_cb();
		page = std::clamp(page, 0, 2);
		m_vis_rows = std::clamp(visible_rows, 1, 512);
		m_disp_cropped = false;
		const int rows = m_vis_rows * m_opt.scale;
		int from = page;
		if (lut_row >= 0)
		{
			// through the gamma table into the fourth page, pixel for pixel
			const float bl = float(std::max(black_margin, 0) * m_opt.scale), br = black_margin > 0 ? float((m_opt.page_cols + black_margin) * m_opt.scale) : 1e9f;
			const uint32_t dyn[3] = {write_params(Params{{-1.0f, -1.0f, 1.0f, float(rows) / float(m_vd_h) * 2 - 1}, {0, 0, 1, 1}, {float(lut_row), bl, br, 0}}), 0, 0};
			voodoo_begin_pass(3);
			vkCmdBindPipeline(m_cb, VK_PIPELINE_BIND_POINT_GRAPHICS, m_vd_pipe_latch);
			vkCmdBindDescriptorSets(m_cb, VK_PIPELINE_BIND_POINT_GRAPHICS, m_vd_pl, 0, 1, &m_vd_set_latch[page], 3, dyn);
			vkCmdDraw(m_cb, 4, 1, 0, 0);
			vkCmdEndRenderPass(m_cb);
			from = 3;
		}
		Img &src = m_vd_page[from];
		barrier(src.img, VK_IMAGE_LAYOUT_GENERAL, VK_IMAGE_LAYOUT_GENERAL,
		        VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT | VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT,
		        VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT, VK_ACCESS_TRANSFER_READ_BIT);
		barrier(m_disp.img, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
		        VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_ACCESS_SHADER_READ_BIT, VK_ACCESS_TRANSFER_WRITE_BIT);
		VkImageCopy c{};
		c.srcSubresource = c.dstSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
		c.extent = {uint32_t(std::min(m_vd_w, page_w())), uint32_t(std::min(rows, page_h())), 1};
		vkCmdCopyImage(m_cb, src.img, VK_IMAGE_LAYOUT_GENERAL, m_disp.img, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &c);
		barrier(m_disp.img, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
		        VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, VK_ACCESS_TRANSFER_WRITE_BIT, VK_ACCESS_SHADER_READ_BIT);
		barrier(src.img, VK_IMAGE_LAYOUT_GENERAL, VK_IMAGE_LAYOUT_GENERAL,
		        VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT | VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,
		        VK_ACCESS_TRANSFER_READ_BIT, VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT);
	}

	static constexpr uint32_t kVdSets = 8;   // the triangles' of each page, the blit's, the latch's of each page
	static constexpr int kVdMaxTris = 8192;  // triangles per draw...
	static constexpr VkDeviceSize kVdRange = VkDeviceSize(kVdMaxTris) * kVoodooTriWords * 4;   // ...and the bytes a storage binding sees
	bool m_vd_ready = false;
	Img m_vd_ram, m_vd_lut, m_vd_blit, m_vd_page[4], m_vd_depth;
	VkRenderPass m_rp_vd = VK_NULL_HANDLE;
	VkFramebuffer m_vd_fb[4] = {};
	int m_vd_w = 0, m_vd_h = 0;
	VkDescriptorSetLayout m_vd_dsl = VK_NULL_HANDLE;
	VkPipelineLayout m_vd_pl = VK_NULL_HANDLE;
	VkDescriptorPool m_vd_pool = VK_NULL_HANDLE;
	VkDescriptorSet m_vd_set_draw[4] = {}, m_vd_set_blit = VK_NULL_HANDLE, m_vd_set_latch[3] = {};
	VkShaderModule m_vd_vs = VK_NULL_HANDLE, m_vd_fs = VK_NULL_HANDLE;
	VkPipeline m_vd_pipe_blit = VK_NULL_HANDLE, m_vd_pipe_latch = VK_NULL_HANDLE;
	std::unordered_map<uint64_t, VkPipeline> m_vd_pipes;   // the triangles' pipelines by their state
	static constexpr int kVdMaxStates = 1024;
	std::unordered_map<uint64_t, std::unordered_map<GpuVoodooState, std::unique_ptr<VdState>, GpuVoodooState::Hash>> m_vd_states;   // ...and those made for one state of the triangles
	std::unique_ptr<VdMaker> m_vd_maker;
	VdState *m_vd_last = nullptr;
	uint64_t m_vd_last_key = 0;
	int m_vd_state_count = 0;
	std::vector<uint32_t> m_vd_blit_rows;

	bool m_has_dual = false, m_zeus_ready = false;
	Img m_ztex_wave, m_ztex_pal, m_ztex_blit;
	VkDescriptorSet m_set_zeus = VK_NULL_HANDLE, m_set_zblit = VK_NULL_HANDLE;
	VkPipeline m_pipe_zeus[4] = {}, m_pipe_zblit = VK_NULL_HANDLE;   // (zeus: bit 0 the depth test, bit 1 the depth write)
	std::vector<uint32_t> m_zblit_rows;

	Buf m_instbuf, m_stage, m_ubo;
	size_t m_instbuf_off = 0, m_stage_off = 0, m_ubo_off = 0;
	Img m_tex_ram, m_tex_pal, m_tex_ovl, m_repl, m_ref;
	VkSampler m_samp_rep = VK_NULL_HANDLE;
	int m_repl_w = 0, m_repl_h = 0, m_ref_w = 0, m_ref_h = 0, m_repl_mips = 1;
	bool m_has_aniso = false;
	bool m_repl_bc7 = false, m_has_bc = false;
	struct Repl { Img img; int w = 0, h = 0, mips = 1; bool bc7 = false; };
	Repl m_repl_more[kReplSets - 1];   // the Voodoo's further arrays of replacement pictures
	Img m_page[3], m_depth[3], m_disp;
	// pages 0 and 1 are the board's; page 2 is for the pictures in between (VideoOptions::interpolate)
	int pages() const { return m_opt.interpolate ? 3 : 2; }
	int pidx(int page) const { return page == 2 && m_opt.interpolate ? 2 : page & 1; }
	static constexpr VkFormat kDepthFormat = VK_FORMAT_D32_SFLOAT;
	VkFramebuffer m_page_fb[3] = {VK_NULL_HANDLE, VK_NULL_HANDLE, VK_NULL_HANDLE};
	VkSampler m_samp_nearest = VK_NULL_HANDLE, m_samp_linear = VK_NULL_HANDLE;

	VkRenderPass m_rp_page = VK_NULL_HANDLE, m_rp_swap = VK_NULL_HANDLE;
	VkDescriptorSetLayout m_dsl = VK_NULL_HANDLE;
	VkPipelineLayout m_pl = VK_NULL_HANDLE;
	VkDescriptorPool m_dpool = VK_NULL_HANDLE;
	VkDescriptorSet m_set_quad = VK_NULL_HANDLE, m_set_ovl = VK_NULL_HANDLE, m_set_present[2] = {};
	VkPipeline m_pipe_smask = VK_NULL_HANDLE, m_pipe_scomp = VK_NULL_HANDLE, m_pipe_sblur = VK_NULL_HANDLE;
	VkRenderPass m_rp_mask = VK_NULL_HANDLE;
	VkFramebuffer m_mask_fb = VK_NULL_HANDLE, m_mask2_fb = VK_NULL_HANDLE;
	Img m_mask, m_mask2;
	VkDescriptorSet m_set_shadow = VK_NULL_HANDLE, m_set_shadow2 = VK_NULL_HANDLE;
	// (shadow_round: mask and second mask of each layer)
	VkRenderPass m_rp_maskl = VK_NULL_HANDLE;
	int m_pass_page = -1;   // the page whose render pass is open (begin_page_pass), or -1
	VkFramebuffer m_maskl_fb[kShadowLayers][2] = {};
	Img m_maskl[kShadowLayers][2];
	VkDescriptorSet m_set_maskl[kShadowLayers][2] = {};
	ShadowPlan m_splan;
	std::vector<int> m_spick;
	bool m_has_clamp = false;
	VkPipeline m_pipe_quad_late = VK_NULL_HANDLE, m_pipe_quad_where = VK_NULL_HANDLE, m_pipe_occ_always = VK_NULL_HANDLE;
	VkPipeline m_pipe_quad_late_occ = VK_NULL_HANDLE, m_pipe_quad_late_order = VK_NULL_HANDLE;   // draw_depth: its occluders; parts in their order
	VkPipeline m_pipe_quad = VK_NULL_HANDLE, m_pipe_occ = VK_NULL_HANDLE, m_pipe_present = VK_NULL_HANDLE, m_pipe_ovl = VK_NULL_HANDLE;
	VkPipeline m_pipe_quad_blend = VK_NULL_HANDLE;   // (m_pipe_quad, blended: pictures with a checkerboard of their own)

	VkSwapchainKHR m_sc = VK_NULL_HANDLE;
	VkSurfaceFormatKHR m_sc_fmt{};
	VkExtent2D m_sc_ext{};
	std::vector<VkImage> m_sc_img;
	std::vector<VkImageView> m_sc_view;
	std::vector<VkFramebuffer> m_sc_fb;
	bool m_sc_dirty = false;
};

} // namespace

std::unique_ptr<IVideoBackend> create_vk_backend() { return std::make_unique<VkBackend>(); }
