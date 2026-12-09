#pragma once
// Linux/X11 standalone native Vulkan presentation. No game window takeover.
#include <xcb/xcb.h>
#include <cstdlib>
#include <limits>

struct Presenter {
    xcb_connection_t* connection{};xcb_window_t window{};xcb_atom_t deleteAtom{},protocolAtom{};
    VkInstance instance{};VkSurfaceKHR surface{};VkDevice device{};VkPhysicalDevice gpu{};
    VkQueue queue{};VkSwapchainKHR chain{};VkCommandPool pool{};VkCommandBuffer cmd{};
    VkSemaphore acquire{},complete{};VkExtent2D extent{};VkFormat format{};
    std::vector<VkImage> images;bool closed=false,rebuild=true;
    static xcb_atom_t atom(xcb_connection_t* c,const char* name){
        auto cookie=xcb_intern_atom(c,0,uint16_t(std::strlen(name)),name);
        auto* reply=xcb_intern_atom_reply(c,cookie,nullptr);
        auto result=reply?reply->atom:XCB_ATOM_NONE;std::free(reply);return result;
    }
    void open(uint32_t w,uint32_t h){
        int screenIndex=0;connection=xcb_connect(nullptr,&screenIndex);
        require(connection&&!xcb_connection_has_error(connection),"cannot connect to X11");
        auto it=xcb_setup_roots_iterator(xcb_get_setup(connection));
        for(int i=0;i<screenIndex&&it.rem;i++)xcb_screen_next(&it);
        require(it.rem>0,"X11 screen unavailable");auto* s=it.data;
        window=xcb_generate_id(connection);uint32_t mask=XCB_EVENT_MASK_STRUCTURE_NOTIFY|XCB_EVENT_MASK_KEY_PRESS;
        auto cookie=xcb_create_window_checked(connection,XCB_COPY_FROM_PARENT,window,s->root,0,0,uint16_t(w),uint16_t(h),0,XCB_WINDOW_CLASS_INPUT_OUTPUT,s->root_visual,XCB_CW_EVENT_MASK,&mask);
        auto* error=xcb_request_check(connection,cookie);if(error){std::free(error);throw std::runtime_error("cannot create X11 window");}
        const char title[]="AirStrike 3D v17 - Vulkan preview";
        xcb_change_property(connection,XCB_PROP_MODE_REPLACE,window,XCB_ATOM_WM_NAME,XCB_ATOM_STRING,8,sizeof(title)-1,title);
        protocolAtom=atom(connection,"WM_PROTOCOLS");deleteAtom=atom(connection,"WM_DELETE_WINDOW");
        if(protocolAtom&&deleteAtom)xcb_change_property(connection,XCB_PROP_MODE_REPLACE,window,protocolAtom,XCB_ATOM_ATOM,32,1,&deleteAtom);
        xcb_map_window(connection,window);xcb_flush(connection);
    }
    void makeSurface(VkInstance i){
        instance=i;VkXcbSurfaceCreateInfoKHR info{VK_STRUCTURE_TYPE_XCB_SURFACE_CREATE_INFO_KHR};
        info.connection=connection;info.window=window;check(vkCreateXcbSurfaceKHR(instance,&info,nullptr,&surface),"XCB Vulkan surface");
    }
    bool poll(){
        if(!connection||xcb_connection_has_error(connection)){closed=true;return false;}
        while(auto* e=xcb_poll_for_event(connection)){
            const auto type=e->response_type&0x7f;
            if(type==XCB_DESTROY_NOTIFY||type==XCB_KEY_PRESS)closed=true;
            if(type==XCB_CONFIGURE_NOTIFY)rebuild=true;
            if(type==XCB_CLIENT_MESSAGE){
                auto* m=reinterpret_cast<xcb_client_message_event_t*>(e);
                if(m->type==protocolAtom&&m->data.data32[0]==deleteAtom)closed=true;
            }
            std::free(e);
        }
        return !closed;
    }
    void attach(VkPhysicalDevice g,VkDevice d,VkQueue q,uint32_t family){
        gpu=g;device=d;queue=q;
        VkCommandPoolCreateInfo cp{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};cp.queueFamilyIndex=family;
        check(vkCreateCommandPool(device,&cp,nullptr,&pool),"presentation command pool");
        VkCommandBufferAllocateInfo ca{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};ca.commandPool=pool;ca.level=VK_COMMAND_BUFFER_LEVEL_PRIMARY;ca.commandBufferCount=1;
        check(vkAllocateCommandBuffers(device,&ca,&cmd),"presentation command buffer");
        VkSemaphoreCreateInfo si{VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO};
        check(vkCreateSemaphore(device,&si,nullptr,&acquire),"acquire semaphore");
        check(vkCreateSemaphore(device,&si,nullptr,&complete),"present semaphore");
    }
    bool recreate(uint32_t w,uint32_t h){
        VkSurfaceCapabilitiesKHR caps{};check(vkGetPhysicalDeviceSurfaceCapabilitiesKHR(gpu,surface,&caps),"surface capabilities");
        require(caps.supportedUsageFlags&VK_IMAGE_USAGE_TRANSFER_DST_BIT,"swapchain cannot accept transfer writes");
        auto ex=caps.currentExtent;
        if(ex.width==UINT32_MAX){ex.width=std::clamp(w,caps.minImageExtent.width,caps.maxImageExtent.width);ex.height=std::clamp(h,caps.minImageExtent.height,caps.maxImageExtent.height);}
        if(!ex.width||!ex.height)return false;
        uint32_t n=0;check(vkGetPhysicalDeviceSurfaceFormatsKHR(gpu,surface,&n,nullptr),"surface formats");
        require(n>0,"no surface formats");std::vector<VkSurfaceFormatKHR> fs(n);check(vkGetPhysicalDeviceSurfaceFormatsKHR(gpu,surface,&n,fs.data()),"surface formats");
        VkFormatProperties src{};vkGetPhysicalDeviceFormatProperties(gpu,VK_FORMAT_R8G8B8A8_UNORM,&src);
        require(src.optimalTilingFeatures&VK_FORMAT_FEATURE_BLIT_SRC_BIT,"offscreen format cannot blit");
        VkSurfaceFormatKHR chosen{};bool found=false;
        for(auto wanted:{VK_FORMAT_B8G8R8A8_UNORM,VK_FORMAT_R8G8B8A8_UNORM,VK_FORMAT_B8G8R8A8_SRGB,VK_FORMAT_R8G8B8A8_SRGB}){
            for(auto f:fs){
                if(f.format!=wanted&&f.format!=VK_FORMAT_UNDEFINED)continue;
                VkFormatProperties p{};vkGetPhysicalDeviceFormatProperties(gpu,wanted,&p);
                if(p.optimalTilingFeatures&VK_FORMAT_FEATURE_BLIT_DST_BIT){chosen={wanted,f.colorSpace};found=true;break;}
            }if(found)break;
        }
        require(found,"no compatible blit destination surface format");
        uint32_t count=caps.minImageCount+1;if(caps.maxImageCount)count=std::min(count,caps.maxImageCount);
        VkCompositeAlphaFlagBitsKHR alpha=VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR;
        for(auto a:{VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR,VK_COMPOSITE_ALPHA_PRE_MULTIPLIED_BIT_KHR,VK_COMPOSITE_ALPHA_POST_MULTIPLIED_BIT_KHR,VK_COMPOSITE_ALPHA_INHERIT_BIT_KHR})if(caps.supportedCompositeAlpha&a){alpha=a;break;}
        VkSwapchainCreateInfoKHR ci{VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR};ci.surface=surface;ci.minImageCount=count;ci.imageFormat=chosen.format;ci.imageColorSpace=chosen.colorSpace;ci.imageExtent=ex;ci.imageArrayLayers=1;ci.imageUsage=VK_IMAGE_USAGE_TRANSFER_DST_BIT;ci.imageSharingMode=VK_SHARING_MODE_EXCLUSIVE;ci.preTransform=caps.currentTransform;ci.compositeAlpha=alpha;ci.presentMode=VK_PRESENT_MODE_FIFO_KHR;ci.clipped=VK_TRUE;ci.oldSwapchain=chain;
        check(vkDeviceWaitIdle(device),"wait resize");VkSwapchainKHR next{};check(vkCreateSwapchainKHR(device,&ci,nullptr,&next),"create swapchain");
        if(chain)vkDestroySwapchainKHR(device,chain,nullptr);chain=next;extent=ex;format=chosen.format;
        n=0;check(vkGetSwapchainImagesKHR(device,chain,&n,nullptr),"swapchain images");images.resize(n);check(vkGetSwapchainImagesKHR(device,chain,&n,images.data()),"swapchain images");rebuild=false;return true;
    }
    bool present(VkImage src,uint32_t w,uint32_t h){
        if(!poll())return false;
        if((rebuild||!chain)&&!recreate(w,h))return false;
        uint32_t i=0;auto r=vkAcquireNextImageKHR(device,chain,UINT64_MAX,acquire,VK_NULL_HANDLE,&i);
        if(r==VK_ERROR_OUT_OF_DATE_KHR){rebuild=true;return false;}
        if(r==VK_SUBOPTIMAL_KHR)rebuild=true;else check(r,"acquire swapchain image");
        check(vkResetCommandPool(device,pool,0),"reset presentation pool");
        VkCommandBufferBeginInfo bi{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};bi.flags=VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;check(vkBeginCommandBuffer(cmd,&bi),"begin present copy");
        VkImageMemoryBarrier b{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER};b.oldLayout=VK_IMAGE_LAYOUT_UNDEFINED;b.newLayout=VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;b.srcQueueFamilyIndex=b.dstQueueFamilyIndex=VK_QUEUE_FAMILY_IGNORED;b.image=images.at(i);b.subresourceRange={VK_IMAGE_ASPECT_COLOR_BIT,0,1,0,1};b.dstAccessMask=VK_ACCESS_TRANSFER_WRITE_BIT;
        vkCmdPipelineBarrier(cmd,VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT,VK_PIPELINE_STAGE_TRANSFER_BIT,0,0,nullptr,0,nullptr,1,&b);
        VkImageBlit bl{};bl.srcSubresource={VK_IMAGE_ASPECT_COLOR_BIT,0,0,1};bl.dstSubresource=bl.srcSubresource;bl.srcOffsets[1]={int32_t(w),int32_t(h),1};bl.dstOffsets[1]={int32_t(extent.width),int32_t(extent.height),1};
        vkCmdBlitImage(cmd,src,VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,images[i],VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,1,&bl,VK_FILTER_NEAREST);
        b.oldLayout=VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;b.newLayout=VK_IMAGE_LAYOUT_PRESENT_SRC_KHR;b.srcAccessMask=VK_ACCESS_TRANSFER_WRITE_BIT;b.dstAccessMask=0;
        vkCmdPipelineBarrier(cmd,VK_PIPELINE_STAGE_TRANSFER_BIT,VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT,0,0,nullptr,0,nullptr,1,&b);
        check(vkEndCommandBuffer(cmd),"end present copy");
        VkPipelineStageFlags stage=VK_PIPELINE_STAGE_TRANSFER_BIT;
        VkSubmitInfo sub{VK_STRUCTURE_TYPE_SUBMIT_INFO};sub.waitSemaphoreCount=1;sub.pWaitSemaphores=&acquire;sub.pWaitDstStageMask=&stage;sub.commandBufferCount=1;sub.pCommandBuffers=&cmd;sub.signalSemaphoreCount=1;sub.pSignalSemaphores=&complete;check(vkQueueSubmit(queue,1,&sub,VK_NULL_HANDLE),"submit present copy");
        VkPresentInfoKHR pi{VK_STRUCTURE_TYPE_PRESENT_INFO_KHR};pi.waitSemaphoreCount=1;pi.pWaitSemaphores=&complete;pi.swapchainCount=1;pi.pSwapchains=&chain;pi.pImageIndices=&i;
        r=vkQueuePresentKHR(queue,&pi);
        // Serial WSI path for correctness; offscreen slots remain asynchronous.
        check(vkQueueWaitIdle(queue),"wait presentation");
        if(r==VK_ERROR_OUT_OF_DATE_KHR||r==VK_SUBOPTIMAL_KHR){rebuild=true;return r==VK_SUBOPTIMAL_KHR;}
        check(r,"queue present");return true;
    }
    void destroyDevice(){
        if(!device)return;
        if(pool)vkDestroyCommandPool(device,pool,nullptr);
        if(acquire)vkDestroySemaphore(device,acquire,nullptr);
        if(complete)vkDestroySemaphore(device,complete,nullptr);
        if(chain)vkDestroySwapchainKHR(device,chain,nullptr);
        device=VK_NULL_HANDLE;
    }
    void destroySurface(){
        if(surface)vkDestroySurfaceKHR(instance,surface,nullptr);surface=VK_NULL_HANDLE;
        if(connection){if(window&&!closed)xcb_destroy_window(connection,window);xcb_disconnect(connection);connection=nullptr;}
    }
};
