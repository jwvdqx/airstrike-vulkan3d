#include "scene.hpp"
#include <vulkan/vulkan.h>
#include <iostream>
#include <algorithm>
#include <cstddef>
#include <cstdlib>
#include <chrono>
#include <string>
#include <memory>
#include <iomanip>
#include <filesystem>
#include <sstream>
static void check(VkResult r,const char* s){if(r!=VK_SUCCESS)throw std::runtime_error(std::string(s)+": VkResult="+std::to_string(r));}
#ifdef ASVK_XCB
#include "present_xcb.hpp"
#endif
struct Buffer {VkBuffer b{};VkDeviceMemory m{};VkDeviceSize capacity{};};
struct Image {VkImage i{};VkDeviceMemory m{};VkImageView v{};};
struct FrameSlot {
    VkFramebuffer framebuffer{}; VkCommandPool pool{}; VkCommandBuffer cmd{}; VkFence fence{};
    Buffer readback; Image color,depth; bool busy=false;
};
struct Renderer {
    VkInstance instance{};VkPhysicalDevice gpu{};VkDevice device{};VkQueue queue{};uint32_t family{};float textureAnisotropy=1.f;bool naturalLighting=true;
    VkRenderPass pass{};VkFramebuffer framebuffer{};VkPipelineLayout layout{};VkPipeline pipeline{},alphaPipeline{},addPipeline{};VkShaderModule vs{},fs{};VkCommandPool pool{};VkFence fence{};Buffer vb,ib,readback,staging;Image color,depth,material;VkSampler sampler{};VkDescriptorSetLayout descriptorLayout{};VkDescriptorPool descriptorPool{};VkDescriptorSet descriptor{};
    VkCommandBuffer cmd{};uint32_t w{},h{};std::vector<DrawRange> ranges;bool prepared=false;uint64_t submittedFrames=0;
    bool windowMode=false;uint64_t presentedFrames=0;
#ifdef ASVK_XCB
    Presenter presenter;
#endif
    FrameSlot spare;bool busy=false;uint64_t geometryUploads=0,geometryHits=0,atlasUploads=0;
    std::vector<SceneVertex> cachedVertices;std::vector<uint32_t> cachedIndices;
    std::vector<uint8_t> cachedTexels;uint32_t cachedLayers{},cachedSize{},cachedMips{};
    ~Renderer(){if(device){vkDeviceWaitIdle(device);
#ifdef ASVK_XCB
    presenter.destroyDevice();
#endif
    destroySlot(spare);if(fence)vkDestroyFence(device,fence,nullptr);if(pool)vkDestroyCommandPool(device,pool,nullptr);for(auto p:{pipeline,alphaPipeline,addPipeline})if(p)vkDestroyPipeline(device,p,nullptr);if(layout)vkDestroyPipelineLayout(device,layout,nullptr);if(descriptorPool)vkDestroyDescriptorPool(device,descriptorPool,nullptr);if(descriptorLayout)vkDestroyDescriptorSetLayout(device,descriptorLayout,nullptr);if(sampler)vkDestroySampler(device,sampler,nullptr);if(vs)vkDestroyShaderModule(device,vs,nullptr);if(fs)vkDestroyShaderModule(device,fs,nullptr);if(framebuffer)vkDestroyFramebuffer(device,framebuffer,nullptr);if(pass)vkDestroyRenderPass(device,pass,nullptr);for(auto* x:{&color,&depth,&material}){if(x->v)vkDestroyImageView(device,x->v,nullptr);if(x->i)vkDestroyImage(device,x->i,nullptr);if(x->m)vkFreeMemory(device,x->m,nullptr);}for(auto* b:{&vb,&ib,&readback,&staging}){if(b->b)vkDestroyBuffer(device,b->b,nullptr);if(b->m)vkFreeMemory(device,b->m,nullptr);}vkDestroyDevice(device,nullptr);} 
#ifdef ASVK_XCB
    presenter.destroySurface();
#endif
    if(instance)vkDestroyInstance(instance,nullptr);}
    void freeBuffer(Buffer& b){if(b.b)vkDestroyBuffer(device,b.b,nullptr);if(b.m)vkFreeMemory(device,b.m,nullptr);b={};}
    void freeImage(Image& i){if(i.v)vkDestroyImageView(device,i.v,nullptr);if(i.i)vkDestroyImage(device,i.i,nullptr);if(i.m)vkFreeMemory(device,i.m,nullptr);i={};}
    void destroySlot(FrameSlot& s){
        if(s.fence)vkDestroyFence(device,s.fence,nullptr);
        if(s.pool)vkDestroyCommandPool(device,s.pool,nullptr);
        if(s.framebuffer)vkDestroyFramebuffer(device,s.framebuffer,nullptr);
        freeImage(s.color);freeImage(s.depth);freeBuffer(s.readback);s={};
    }
    void rotateSlot(){
        std::swap(framebuffer,spare.framebuffer);std::swap(pool,spare.pool);std::swap(cmd,spare.cmd);
        std::swap(fence,spare.fence);std::swap(readback,spare.readback);
        std::swap(color,spare.color);std::swap(depth,spare.depth);std::swap(busy,spare.busy);
    }
    void waitSlot(VkFence f,bool& pending){
        if(pending){check(vkWaitForFences(device,1,&f,VK_TRUE,UINT64_MAX),"wait frame slot");pending=false;}
    }
    void drain(){waitSlot(fence,busy);waitSlot(spare.fence,spare.busy);}
    uint32_t memory(uint32_t bits,VkMemoryPropertyFlags flags){VkPhysicalDeviceMemoryProperties p{};vkGetPhysicalDeviceMemoryProperties(gpu,&p);for(uint32_t i=0;i<p.memoryTypeCount;i++)if((bits&(1u<<i))&&(p.memoryTypes[i].propertyFlags&flags)==flags)return i;throw std::runtime_error("no compatible memory type");}
    void init(bool window=false){windowMode=window;const char* mode=std::getenv("ASVK_LIGHTING");naturalLighting=!mode||std::string(mode)!="legacy";
#ifdef ASVK_XCB
        if(windowMode)presenter.open(1280,800);
#else
        require(!windowMode,"window presentation not compiled");
#endif
        VkApplicationInfo app{VK_STRUCTURE_TYPE_APPLICATION_INFO};app.pApplicationName="AirStrike v17 terrain replay";app.apiVersion=VK_API_VERSION_1_0;VkInstanceCreateInfo ii{VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO};ii.pApplicationInfo=&app;
#ifdef ASVK_XCB
        const char* exts[]={VK_KHR_SURFACE_EXTENSION_NAME,VK_KHR_XCB_SURFACE_EXTENSION_NAME};if(windowMode){ii.enabledExtensionCount=2;ii.ppEnabledExtensionNames=exts;}
#endif
        check(vkCreateInstance(&ii,nullptr,&instance),"create instance");
#ifdef ASVK_XCB
        if(windowMode)presenter.makeSurface(instance);
#endif
        uint32_t n=0;check(vkEnumeratePhysicalDevices(instance,&n,nullptr),"enumerate devices");require(n>0,"no Vulkan physical device");std::vector<VkPhysicalDevice> devices(n);check(vkEnumeratePhysicalDevices(instance,&n,devices.data()),"enumerate devices");
        for(auto d:devices){uint32_t qn=0;vkGetPhysicalDeviceQueueFamilyProperties(d,&qn,nullptr);std::vector<VkQueueFamilyProperties> qp(qn);vkGetPhysicalDeviceQueueFamilyProperties(d,&qn,qp.data());for(uint32_t j=0;j<qn;j++)if(qp[j].queueCount&&(qp[j].queueFlags&VK_QUEUE_GRAPHICS_BIT)){
#ifdef ASVK_XCB
            if(windowMode){VkBool32 supported=VK_FALSE;check(vkGetPhysicalDeviceSurfaceSupportKHR(d,j,presenter.surface,&supported),"present support");if(!supported)continue;}
#endif
            gpu=d;family=j;break;}if(gpu)break;}require(gpu!=VK_NULL_HANDLE,"no graphics queue");VkPhysicalDeviceProperties props{};vkGetPhysicalDeviceProperties(gpu,&props);std::cout<<"Vulkan GPU: "<<props.deviceName<<"\n";float priority=1;VkDeviceQueueCreateInfo q{VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO};q.queueFamilyIndex=family;q.queueCount=1;q.pQueuePriorities=&priority;VkDeviceCreateInfo di{VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO};di.queueCreateInfoCount=1;di.pQueueCreateInfos=&q;const char* dext=VK_KHR_SWAPCHAIN_EXTENSION_NAME;if(windowMode){di.enabledExtensionCount=1;di.ppEnabledExtensionNames=&dext;}VkPhysicalDeviceFeatures available{},enabled{};vkGetPhysicalDeviceFeatures(gpu,&available);if(available.samplerAnisotropy){enabled.samplerAnisotropy=VK_TRUE;textureAnisotropy=std::min(8.f,props.limits.maxSamplerAnisotropy);}di.pEnabledFeatures=&enabled;check(vkCreateDevice(gpu,&di,nullptr,&device),"create device");vkGetDeviceQueue(device,family,0,&queue);
#ifdef ASVK_XCB
        if(windowMode)presenter.attach(gpu,device,queue,family);
#endif
    }
    void buffer(Buffer& b,VkDeviceSize size,VkBufferUsageFlags usage,const void* contents=nullptr){VkBufferCreateInfo ci{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};ci.size=size;b.capacity=size;ci.usage=usage;ci.sharingMode=VK_SHARING_MODE_EXCLUSIVE;check(vkCreateBuffer(device,&ci,nullptr,&b.b),"create buffer");VkMemoryRequirements req{};vkGetBufferMemoryRequirements(device,b.b,&req);VkMemoryAllocateInfo ma{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};ma.allocationSize=req.size;ma.memoryTypeIndex=memory(req.memoryTypeBits,VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT|VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);check(vkAllocateMemory(device,&ma,nullptr,&b.m),"allocate buffer");check(vkBindBufferMemory(device,b.b,b.m,0),"bind buffer");if(contents){void* p;check(vkMapMemory(device,b.m,0,size,0,&p),"map upload");std::memcpy(p,contents,size);vkUnmapMemory(device,b.m);}}
    void image(Image& im,uint32_t w,uint32_t h,VkFormat fmt,VkImageUsageFlags usage,VkImageAspectFlags aspect,uint32_t layers=1,uint32_t mips=1,bool array=false){VkImageCreateInfo ci{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};ci.imageType=VK_IMAGE_TYPE_2D;ci.format=fmt;ci.extent={w,h,1};ci.mipLevels=mips;ci.arrayLayers=layers;ci.samples=VK_SAMPLE_COUNT_1_BIT;ci.tiling=VK_IMAGE_TILING_OPTIMAL;ci.usage=usage;ci.sharingMode=VK_SHARING_MODE_EXCLUSIVE;ci.initialLayout=VK_IMAGE_LAYOUT_UNDEFINED;check(vkCreateImage(device,&ci,nullptr,&im.i),"create image");VkMemoryRequirements req{};vkGetImageMemoryRequirements(device,im.i,&req);VkMemoryAllocateInfo ma{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};ma.allocationSize=req.size;ma.memoryTypeIndex=memory(req.memoryTypeBits,VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);check(vkAllocateMemory(device,&ma,nullptr,&im.m),"allocate image");check(vkBindImageMemory(device,im.i,im.m,0),"bind image");VkImageViewCreateInfo iv{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};iv.image=im.i;iv.viewType=array?VK_IMAGE_VIEW_TYPE_2D_ARRAY:VK_IMAGE_VIEW_TYPE_2D;iv.format=fmt;iv.subresourceRange={aspect,0,mips,0,layers};check(vkCreateImageView(device,&iv,nullptr,&im.v),"image view");}
    VkShaderModule shader(const char* path){std::ifstream f(path,std::ios::binary|std::ios::ate);require(bool(f),"cannot open SPIR-V");auto n=f.tellg();require(n>0&&n%4==0&&n<16*1024*1024,"invalid SPIR-V size");std::vector<uint32_t> words(size_t(n)/4);f.seekg(0);require(bool(f.read(reinterpret_cast<char*>(words.data()),n))&&words[0]==0x07230203,"invalid SPIR-V");VkShaderModuleCreateInfo ci{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};ci.codeSize=size_t(n);ci.pCode=words.data();VkShaderModule m{};check(vkCreateShaderModule(device,&ci,nullptr,&m),"shader module");return m;}
    void beginCommands(){
        waitSlot(fence,busy);
        check(vkResetCommandPool(device,pool,0),"reset command pool");
        VkCommandBufferBeginInfo begin{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
        begin.flags=VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
        check(vkBeginCommandBuffer(cmd,&begin),"begin command");
    }
    void submitAndWait(bool wait=true){
        check(vkEndCommandBuffer(cmd),"end command");
        check(vkResetFences(device,1,&fence),"reset fence");
        VkSubmitInfo submit{VK_STRUCTURE_TYPE_SUBMIT_INFO};submit.commandBufferCount=1;submit.pCommandBuffers=&cmd;
        check(vkQueueSubmit(queue,1,&submit,fence),"submit");
        busy=true;if(wait)waitSlot(fence,busy);
    }
    void prepare(const Scene& scene,uint32_t width,uint32_t height,const char* vert,const char* frag){
        require(device&&!prepared&&!pool,"renderer must be initialized and prepared only once");
        w=width;h=height;require(w>0&&h>0,"invalid render extent");ranges=drawRanges(scene);
        const auto rgba=VK_FORMAT_R8G8B8A8_UNORM;VkFormat zfmt=VK_FORMAT_D32_SFLOAT;VkFormatProperties fp{};vkGetPhysicalDeviceFormatProperties(gpu,zfmt,&fp);if(!(fp.optimalTilingFeatures&VK_FORMAT_FEATURE_DEPTH_STENCIL_ATTACHMENT_BIT))zfmt=VK_FORMAT_D16_UNORM;
        image(color,w,h,rgba,VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT|VK_IMAGE_USAGE_TRANSFER_SRC_BIT,VK_IMAGE_ASPECT_COLOR_BIT);image(depth,w,h,zfmt,VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT,VK_IMAGE_ASPECT_DEPTH_BIT);
        buffer(vb,scene.vertices.size()*sizeof(SceneVertex),VK_BUFFER_USAGE_VERTEX_BUFFER_BIT,scene.vertices.data());buffer(ib,scene.indices.size()*4,VK_BUFFER_USAGE_INDEX_BUFFER_BIT,scene.indices.data());buffer(readback,VkDeviceSize(w)*h*4,VK_BUFFER_USAGE_TRANSFER_DST_BIT);
        VkPhysicalDeviceProperties props{};vkGetPhysicalDeviceProperties(gpu,&props);require(scene.size<=props.limits.maxImageDimension2D&&scene.layers<=props.limits.maxImageArrayLayers,"material image exceeds GPU limits");VkFormatProperties textureProps{};vkGetPhysicalDeviceFormatProperties(gpu,rgba,&textureProps);require((textureProps.optimalTilingFeatures&(VK_FORMAT_FEATURE_SAMPLED_IMAGE_BIT|VK_FORMAT_FEATURE_SAMPLED_IMAGE_FILTER_LINEAR_BIT))==(VK_FORMAT_FEATURE_SAMPLED_IMAGE_BIT|VK_FORMAT_FEATURE_SAMPLED_IMAGE_FILTER_LINEAR_BIT),"RGBA8 linear sampled images unavailable");
        image(material,scene.size,scene.size,rgba,VK_IMAGE_USAGE_TRANSFER_DST_BIT|VK_IMAGE_USAGE_SAMPLED_BIT,VK_IMAGE_ASPECT_COLOR_BIT,scene.layers,scene.mips,true);buffer(staging,scene.texels.size(),VK_BUFFER_USAGE_TRANSFER_SRC_BIT,scene.texels.data());
        VkSamplerCreateInfo si{VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO};si.magFilter=si.minFilter=VK_FILTER_LINEAR;si.mipmapMode=VK_SAMPLER_MIPMAP_MODE_LINEAR;si.addressModeU=si.addressModeV=si.addressModeW=VK_SAMPLER_ADDRESS_MODE_REPEAT;si.maxLod=float(scene.mips-1);si.anisotropyEnable=textureAnisotropy>1.f;si.maxAnisotropy=textureAnisotropy;check(vkCreateSampler(device,&si,nullptr,&sampler),"material sampler");
        VkDescriptorSetLayoutBinding dlb{0,VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,1,VK_SHADER_STAGE_FRAGMENT_BIT,nullptr};VkDescriptorSetLayoutCreateInfo dli{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};dli.bindingCount=1;dli.pBindings=&dlb;check(vkCreateDescriptorSetLayout(device,&dli,nullptr,&descriptorLayout),"material descriptor layout");VkDescriptorPoolSize dps{VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,1};VkDescriptorPoolCreateInfo dpi{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};dpi.maxSets=1;dpi.poolSizeCount=1;dpi.pPoolSizes=&dps;check(vkCreateDescriptorPool(device,&dpi,nullptr,&descriptorPool),"descriptor pool");VkDescriptorSetAllocateInfo dai{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};dai.descriptorPool=descriptorPool;dai.descriptorSetCount=1;dai.pSetLayouts=&descriptorLayout;check(vkAllocateDescriptorSets(device,&dai,&descriptor),"material descriptor");VkDescriptorImageInfo dii{sampler,material.v,VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};VkWriteDescriptorSet wr{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};wr.dstSet=descriptor;wr.dstBinding=0;wr.descriptorCount=1;wr.descriptorType=VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;wr.pImageInfo=&dii;vkUpdateDescriptorSets(device,1,&wr,0,nullptr);
        VkAttachmentDescription att[2]{};att[0].format=rgba;att[0].samples=VK_SAMPLE_COUNT_1_BIT;att[0].loadOp=VK_ATTACHMENT_LOAD_OP_CLEAR;att[0].storeOp=VK_ATTACHMENT_STORE_OP_STORE;att[0].stencilLoadOp=VK_ATTACHMENT_LOAD_OP_DONT_CARE;att[0].stencilStoreOp=VK_ATTACHMENT_STORE_OP_DONT_CARE;att[0].initialLayout=VK_IMAGE_LAYOUT_UNDEFINED;att[0].finalLayout=VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;att[1]=att[0];att[1].format=zfmt;att[1].storeOp=VK_ATTACHMENT_STORE_OP_DONT_CARE;att[1].finalLayout=VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;
        VkAttachmentReference c{0,VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL},z{1,VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL};VkSubpassDescription sp{};sp.pipelineBindPoint=VK_PIPELINE_BIND_POINT_GRAPHICS;sp.colorAttachmentCount=1;sp.pColorAttachments=&c;sp.pDepthStencilAttachment=&z;VkSubpassDependency deps[2]{};deps[0].srcSubpass=VK_SUBPASS_EXTERNAL;deps[0].dstSubpass=0;deps[0].srcStageMask=VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT;deps[0].dstStageMask=VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT|VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT;deps[0].dstAccessMask=VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT|VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;deps[1].srcSubpass=0;deps[1].dstSubpass=VK_SUBPASS_EXTERNAL;deps[1].srcStageMask=VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;deps[1].srcAccessMask=VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;deps[1].dstStageMask=VK_PIPELINE_STAGE_TRANSFER_BIT;deps[1].dstAccessMask=VK_ACCESS_TRANSFER_READ_BIT;VkRenderPassCreateInfo rp{VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO};rp.attachmentCount=2;rp.pAttachments=att;rp.subpassCount=1;rp.pSubpasses=&sp;rp.dependencyCount=2;rp.pDependencies=deps;check(vkCreateRenderPass(device,&rp,nullptr,&pass),"render pass");
        VkImageView views[]={color.v,depth.v};VkFramebufferCreateInfo fb{VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO};fb.renderPass=pass;fb.attachmentCount=2;fb.pAttachments=views;fb.width=w;fb.height=h;fb.layers=1;check(vkCreateFramebuffer(device,&fb,nullptr,&framebuffer),"framebuffer");
        vs=shader(vert);fs=shader(frag);VkPipelineShaderStageCreateInfo stages[2]{};for(auto& s:stages){s.sType=VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;s.pName="main";}stages[0].stage=VK_SHADER_STAGE_VERTEX_BIT;stages[0].module=vs;stages[1].stage=VK_SHADER_STAGE_FRAGMENT_BIT;stages[1].module=fs;
        VkVertexInputBindingDescription binding{0,sizeof(SceneVertex),VK_VERTEX_INPUT_RATE_VERTEX};VkVertexInputAttributeDescription attrs[]={{0,0,VK_FORMAT_R32G32B32_SFLOAT,offsetof(SceneVertex,p)},{1,0,VK_FORMAT_R32G32B32_SFLOAT,offsetof(SceneVertex,n)},{2,0,VK_FORMAT_R32G32_SFLOAT,offsetof(SceneVertex,uv)},{3,0,VK_FORMAT_R32G32B32A32_SFLOAT,offsetof(SceneVertex,mat)}};VkPipelineVertexInputStateCreateInfo vi{VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO};vi.vertexBindingDescriptionCount=1;vi.pVertexBindingDescriptions=&binding;vi.vertexAttributeDescriptionCount=4;vi.pVertexAttributeDescriptions=attrs;VkPipelineInputAssemblyStateCreateInfo ia{VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO};ia.topology=VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
        VkViewport viewport{0,0,float(w),float(h),0,1};VkRect2D sc{{0,0},{w,h}};VkPipelineViewportStateCreateInfo vp{VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO};vp.viewportCount=vp.scissorCount=1;vp.pViewports=&viewport;vp.pScissors=&sc;VkPipelineRasterizationStateCreateInfo rs{VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO};rs.polygonMode=VK_POLYGON_MODE_FILL;rs.cullMode=VK_CULL_MODE_NONE;rs.frontFace=VK_FRONT_FACE_COUNTER_CLOCKWISE;rs.lineWidth=1;VkPipelineMultisampleStateCreateInfo ms{VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO};ms.rasterizationSamples=VK_SAMPLE_COUNT_1_BIT;VkPipelineDepthStencilStateCreateInfo ds{VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO};ds.depthTestEnable=ds.depthWriteEnable=VK_TRUE;ds.depthCompareOp=VK_COMPARE_OP_LESS_OR_EQUAL;VkPipelineColorBlendAttachmentState ba{};ba.colorWriteMask=15;VkPipelineColorBlendStateCreateInfo bs{VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO};bs.attachmentCount=1;bs.pAttachments=&ba;
        VkPushConstantRange push{VK_SHADER_STAGE_VERTEX_BIT|VK_SHADER_STAGE_FRAGMENT_BIT,0,128};VkPipelineLayoutCreateInfo pl{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};pl.setLayoutCount=1;pl.pSetLayouts=&descriptorLayout;pl.pushConstantRangeCount=1;pl.pPushConstantRanges=&push;check(vkCreatePipelineLayout(device,&pl,nullptr,&layout),"pipeline layout");VkGraphicsPipelineCreateInfo gp{VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO};gp.stageCount=2;gp.pStages=stages;gp.pVertexInputState=&vi;gp.pInputAssemblyState=&ia;gp.pViewportState=&vp;gp.pRasterizationState=&rs;gp.pMultisampleState=&ms;gp.pDepthStencilState=&ds;gp.pColorBlendState=&bs;gp.layout=layout;gp.renderPass=pass;gp.basePipelineIndex=-1;check(vkCreateGraphicsPipelines(device,VK_NULL_HANDLE,1,&gp,nullptr,&pipeline),"graphics pipeline");
        ds.depthWriteEnable=VK_FALSE;ba.blendEnable=VK_TRUE;ba.srcColorBlendFactor=VK_BLEND_FACTOR_SRC_ALPHA;ba.dstColorBlendFactor=VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;ba.colorBlendOp=VK_BLEND_OP_ADD;ba.srcAlphaBlendFactor=VK_BLEND_FACTOR_ONE;ba.dstAlphaBlendFactor=VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;ba.alphaBlendOp=VK_BLEND_OP_ADD;check(vkCreateGraphicsPipelines(device,VK_NULL_HANDLE,1,&gp,nullptr,&alphaPipeline),"alpha pipeline");
        ba.srcColorBlendFactor=VK_BLEND_FACTOR_ONE;ba.dstColorBlendFactor=VK_BLEND_FACTOR_ONE;ba.srcAlphaBlendFactor=VK_BLEND_FACTOR_ZERO;ba.dstAlphaBlendFactor=VK_BLEND_FACTOR_ONE;check(vkCreateGraphicsPipelines(device,VK_NULL_HANDLE,1,&gp,nullptr,&addPipeline),"additive pipeline");
        VkCommandPoolCreateInfo cp{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};cp.queueFamilyIndex=family;check(vkCreateCommandPool(device,&cp,nullptr,&pool),"command pool");VkCommandBufferAllocateInfo ca{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};ca.commandPool=pool;ca.level=VK_COMMAND_BUFFER_LEVEL_PRIMARY;ca.commandBufferCount=1;check(vkAllocateCommandBuffers(device,&ca,&cmd),"command buffer");
        VkFenceCreateInfo fc{VK_STRUCTURE_TYPE_FENCE_CREATE_INFO};check(vkCreateFence(device,&fc,nullptr,&fence),"fence");
        beginCommands();
        VkImageMemoryBarrier texBarrier{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER};texBarrier.oldLayout=VK_IMAGE_LAYOUT_UNDEFINED;texBarrier.newLayout=VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;texBarrier.srcQueueFamilyIndex=texBarrier.dstQueueFamilyIndex=VK_QUEUE_FAMILY_IGNORED;texBarrier.image=material.i;texBarrier.subresourceRange={VK_IMAGE_ASPECT_COLOR_BIT,0,scene.mips,0,scene.layers};texBarrier.dstAccessMask=VK_ACCESS_TRANSFER_WRITE_BIT;vkCmdPipelineBarrier(cmd,VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT,VK_PIPELINE_STAGE_TRANSFER_BIT,0,0,nullptr,0,nullptr,1,&texBarrier);
        std::vector<VkBufferImageCopy> uploads;VkDeviceSize byteOffset=0;for(uint32_t mip=0;mip<scene.mips;mip++){uint32_t dim=std::max(1u,scene.size>>mip);VkBufferImageCopy region{};region.bufferOffset=byteOffset;region.imageSubresource={VK_IMAGE_ASPECT_COLOR_BIT,mip,0,scene.layers};region.imageExtent={dim,dim,1};uploads.push_back(region);byteOffset+=VkDeviceSize(dim)*dim*scene.layers*4;}require(byteOffset==scene.texels.size(),"material mip size mismatch");vkCmdCopyBufferToImage(cmd,staging.b,material.i,VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,uint32_t(uploads.size()),uploads.data());texBarrier.oldLayout=VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;texBarrier.newLayout=VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;texBarrier.srcAccessMask=VK_ACCESS_TRANSFER_WRITE_BIT;texBarrier.dstAccessMask=VK_ACCESS_SHADER_READ_BIT;vkCmdPipelineBarrier(cmd,VK_PIPELINE_STAGE_TRANSFER_BIT,VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT,0,0,nullptr,0,nullptr,1,&texBarrier);
        submitAndWait();
        // Upload completes before releasing temporary host staging memory.
        check(vkResetCommandPool(device,pool,0),"reset upload commands");
        vkDestroyBuffer(device,staging.b,nullptr);vkFreeMemory(device,staging.m,nullptr);staging={};
        // Independent color/depth/framebuffer, readback and command resources for slot 2.
        image(spare.color,w,h,rgba,VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT|VK_IMAGE_USAGE_TRANSFER_SRC_BIT,VK_IMAGE_ASPECT_COLOR_BIT);
        image(spare.depth,w,h,zfmt,VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT,VK_IMAGE_ASPECT_DEPTH_BIT);
        buffer(spare.readback,VkDeviceSize(w)*h*4,VK_BUFFER_USAGE_TRANSFER_DST_BIT);
        VkImageView spareViews[]={spare.color.v,spare.depth.v};fb.pAttachments=spareViews;
        check(vkCreateFramebuffer(device,&fb,nullptr,&spare.framebuffer),"second framebuffer");
        check(vkCreateCommandPool(device,&cp,nullptr,&spare.pool),"second command pool");
        ca.commandPool=spare.pool;check(vkAllocateCommandBuffers(device,&ca,&spare.cmd),"second command buffer");
        check(vkCreateFence(device,&fc,nullptr,&spare.fence),"second fence");
        cachedVertices=scene.vertices;cachedIndices=scene.indices;cachedTexels=scene.texels;
        cachedLayers=scene.layers;cachedSize=scene.size;cachedMips=scene.mips;geometryUploads=1;atlasUploads=1;
        prepared=true;
    }
    bool sameAtlas(const Scene& s)const{
        return cachedLayers==s.layers&&cachedSize==s.size&&cachedMips==s.mips&&cachedTexels==s.texels;
    }
    void updateBuffer(Buffer& b,VkDeviceSize size,VkBufferUsageFlags usage,const void* data){
        if(size>b.capacity){
            freeBuffer(b);VkDeviceSize capacity=size+size/4;
            buffer(b,capacity,usage);
        }
        void* p;check(vkMapMemory(device,b.m,0,size,0,&p),"map dynamic geometry");
        std::memcpy(p,data,size);vkUnmapMemory(device,b.m);
    }
    void replaceAtlas(const Scene& scene){
        if(sameAtlas(scene))return;
        drain();check(vkResetCommandPool(device,pool,0),"reset atlas commands");
        // Descriptor set and pipeline layout remain stable. No window/device teardown.
        freeImage(material);if(sampler){vkDestroySampler(device,sampler,nullptr);sampler=VK_NULL_HANDLE;}
        VkPhysicalDeviceProperties props{};vkGetPhysicalDeviceProperties(gpu,&props);
        require(scene.size<=props.limits.maxImageDimension2D&&scene.layers<=props.limits.maxImageArrayLayers,"atlas exceeds GPU limits");
        image(material,scene.size,scene.size,VK_FORMAT_R8G8B8A8_UNORM,VK_IMAGE_USAGE_TRANSFER_DST_BIT|VK_IMAGE_USAGE_SAMPLED_BIT,VK_IMAGE_ASPECT_COLOR_BIT,scene.layers,scene.mips,true);
        buffer(staging,scene.texels.size(),VK_BUFFER_USAGE_TRANSFER_SRC_BIT,scene.texels.data());
        VkSamplerCreateInfo si{VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO};si.magFilter=si.minFilter=VK_FILTER_LINEAR;si.mipmapMode=VK_SAMPLER_MIPMAP_MODE_LINEAR;si.addressModeU=si.addressModeV=si.addressModeW=VK_SAMPLER_ADDRESS_MODE_REPEAT;si.maxLod=float(scene.mips-1);si.anisotropyEnable=textureAnisotropy>1.f;si.maxAnisotropy=textureAnisotropy;check(vkCreateSampler(device,&si,nullptr,&sampler),"replacement sampler");
        beginCommands();
        VkImageMemoryBarrier texBarrier{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER};texBarrier.oldLayout=VK_IMAGE_LAYOUT_UNDEFINED;texBarrier.newLayout=VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;texBarrier.srcQueueFamilyIndex=texBarrier.dstQueueFamilyIndex=VK_QUEUE_FAMILY_IGNORED;texBarrier.image=material.i;texBarrier.subresourceRange={VK_IMAGE_ASPECT_COLOR_BIT,0,scene.mips,0,scene.layers};texBarrier.dstAccessMask=VK_ACCESS_TRANSFER_WRITE_BIT;vkCmdPipelineBarrier(cmd,VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT,VK_PIPELINE_STAGE_TRANSFER_BIT,0,0,nullptr,0,nullptr,1,&texBarrier);
        std::vector<VkBufferImageCopy> uploads;VkDeviceSize byteOffset=0;for(uint32_t mip=0;mip<scene.mips;mip++){uint32_t dim=std::max(1u,scene.size>>mip);VkBufferImageCopy region{};region.bufferOffset=byteOffset;region.imageSubresource={VK_IMAGE_ASPECT_COLOR_BIT,mip,0,scene.layers};region.imageExtent={dim,dim,1};uploads.push_back(region);byteOffset+=VkDeviceSize(dim)*dim*scene.layers*4;}require(byteOffset==scene.texels.size(),"material mip size mismatch");vkCmdCopyBufferToImage(cmd,staging.b,material.i,VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,uint32_t(uploads.size()),uploads.data());texBarrier.oldLayout=VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;texBarrier.newLayout=VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;texBarrier.srcAccessMask=VK_ACCESS_TRANSFER_WRITE_BIT;texBarrier.dstAccessMask=VK_ACCESS_SHADER_READ_BIT;vkCmdPipelineBarrier(cmd,VK_PIPELINE_STAGE_TRANSFER_BIT,VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT,0,0,nullptr,0,nullptr,1,&texBarrier);

        submitAndWait();check(vkResetCommandPool(device,pool,0),"reset atlas upload");freeBuffer(staging);
        VkDescriptorImageInfo info{sampler,material.v,VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};VkWriteDescriptorSet wr{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};wr.dstSet=descriptor;wr.dstBinding=0;wr.descriptorCount=1;wr.descriptorType=VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;wr.pImageInfo=&info;vkUpdateDescriptorSets(device,1,&wr,0,nullptr);
        cachedTexels=scene.texels;cachedLayers=scene.layers;cachedSize=scene.size;cachedMips=scene.mips;++atlasUploads;
    }
    bool windowOpen(){
#ifdef ASVK_XCB
        return !windowMode||presenter.poll();
#else
        return !windowMode;
#endif
    }
    void updateGeometry(const Scene& s){
        require(prepared,"prepare scene first");replaceAtlas(s);
        bool v=s.vertices.size()!=cachedVertices.size()||std::memcmp(s.vertices.data(),cachedVertices.data(),s.vertices.size()*sizeof(SceneVertex));
        bool i=s.indices!=cachedIndices;
        if(!v&&!i){++geometryHits;return;}
        // GPU may still read shared mesh buffers from both frame slots.
        drain();
        if(v){updateBuffer(vb,s.vertices.size()*sizeof(SceneVertex),VK_BUFFER_USAGE_VERTEX_BUFFER_BIT,s.vertices.data());cachedVertices=s.vertices;}
        if(i){updateBuffer(ib,s.indices.size()*4,VK_BUFFER_USAGE_INDEX_BUFFER_BIT,s.indices.data());cachedIndices=s.indices;}
        ranges=drawRanges(s);++geometryUploads;
    }
    // Same static scene and render extent; per-frame camera/environment constants
    // are independent of persistent pipelines, textures and mesh buffers.
    void drawFrame(const V17Header& f,const char* out){
        require(prepared,"prepare scene first");
        beginCommands();
        VkRect2D sc{{0,0},{w,h}};
        VkPushConstantRange push{VK_SHADER_STAGE_VERTEX_BIT|VK_SHADER_STAGE_FRAGMENT_BIT,0,128};
        VkClearValue clears[2]{};for(int k=0;k<3;k++)clears[0].color.float32[k]=std::clamp(f.fogColor[k],0.f,1.f);clears[0].color.float32[3]=1;clears[1].depthStencil={1,0};VkRenderPassBeginInfo rb{VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO};rb.renderPass=pass;rb.framebuffer=framebuffer;rb.renderArea=sc;rb.clearValueCount=2;rb.pClearValues=clears;vkCmdBeginRenderPass(cmd,&rb,VK_SUBPASS_CONTENTS_INLINE);vkCmdBindPipeline(cmd,VK_PIPELINE_BIND_POINT_GRAPHICS,pipeline);vkCmdBindDescriptorSets(cmd,VK_PIPELINE_BIND_POINT_GRAPHICS,layout,0,1,&descriptor,0,nullptr);VkDeviceSize offset=0;vkCmdBindVertexBuffers(cmd,0,1,&vb.b,&offset);vkCmdBindIndexBuffer(cmd,ib.b,0,VK_INDEX_TYPE_UINT32);
        auto projection=vulkanProjection(f.projection);auto mvp=multiply(projection.data(),f.view);float pc[32]{};std::copy(mvp.begin(),mvp.end(),pc);for(int k=0;k<4;k++){pc[16+k]=f.view[k*4+2];pc[20+k]=f.sunDir[k];pc[24+k]=f.sunColor[k];pc[28+k]=f.fogColor[k];}pc[27]=naturalLighting?1.f:0.f;pc[23]=f.fogParams[0]==9729?f.fogParams[2]:0;pc[31]=f.fogParams[0]==9729?f.fogParams[1]:0;vkCmdPushConstants(cmd,layout,push.stageFlags,0,sizeof pc,pc);for(auto range:ranges){vkCmdBindPipeline(cmd,VK_PIPELINE_BIND_POINT_GRAPHICS,range.mode==2?alphaPipeline:range.mode==3?addPipeline:pipeline);vkCmdDrawIndexed(cmd,range.count,1,range.first,0,0);}vkCmdEndRenderPass(cmd);
        if(out){
        VkBufferImageCopy copy{};copy.imageSubresource={VK_IMAGE_ASPECT_COLOR_BIT,0,0,1};copy.imageExtent={w,h,1};vkCmdCopyImageToBuffer(cmd,color.i,VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,readback.b,1,&copy);VkBufferMemoryBarrier barrier{VK_STRUCTURE_TYPE_BUFFER_MEMORY_BARRIER};barrier.srcAccessMask=VK_ACCESS_TRANSFER_WRITE_BIT;barrier.dstAccessMask=VK_ACCESS_HOST_READ_BIT;barrier.srcQueueFamilyIndex=barrier.dstQueueFamilyIndex=VK_QUEUE_FAMILY_IGNORED;barrier.buffer=readback.b;barrier.size=VK_WHOLE_SIZE;vkCmdPipelineBarrier(cmd,VK_PIPELINE_STAGE_TRANSFER_BIT,VK_PIPELINE_STAGE_HOST_BIT,0,0,nullptr,1,&barrier,0,nullptr);
        }
        submitAndWait(out!=nullptr||windowMode);++submittedFrames;
#ifdef ASVK_XCB
        if(windowMode&&presenter.present(color.i,w,h))++presentedFrames;
#endif
        if(!out){rotateSlot();return;}
        void* p;check(vkMapMemory(device,readback.m,0,VK_WHOLE_SIZE,0,&p),"map output");std::ofstream output(out,std::ios::binary);if(output){output<<"P6\n"<<w<<" "<<h<<"\n255\n";auto* bytes=static_cast<const char*>(p);for(size_t i=0;i<size_t(w)*h;i++)output.write(bytes+4*i,3);}vkUnmapMemory(device,readback.m);require(bool(output),"could not write output");std::cout<<"Native Vulkan scene rendered: "<<out<<"\n";rotateSlot();
    }
};
// Sequence input: each line contains two std::quoted paths, relative to the
// manifest directory or absolute. A complete capture/scene pair is required.
static int sequence(const char* manifest,const char* vert,const char* frag,const char* out){
    std::ifstream in(manifest);require(bool(in),"cannot open sequence manifest");
    std::filesystem::path dir=std::filesystem::absolute(manifest).parent_path();
    std::vector<std::pair<std::string,std::string>> entries;
    std::string line;
    while(std::getline(in,line)){
        if(line.empty()||line[0]=='#')continue;
        std::istringstream row(line);std::string f,s,extra;
        require(bool(row>>std::quoted(f)>>std::quoted(s))&&!(row>>extra),"invalid sequence entry");
        entries.emplace_back((dir/f).string(),(dir/s).string());
        require(entries.size()<=600,"too many sequence entries");
    }
    require(!entries.empty(),"empty sequence");
    std::unique_ptr<Renderer> r;
    for(size_t i=0;i<entries.size();i++){
        const auto& e=entries[i];auto frame=readFrame(e.first.c_str());auto s=readScene(e.second.c_str());
        sortTransparency(s,frame.h.view);
        if(!r){r=std::make_unique<Renderer>();r->init();r->prepare(s,1280,800,vert,frag);}
        else r->updateGeometry(s);
        r->drawFrame(frame.h,i+1==entries.size()?out:nullptr);
    }
    r->drain();
    std::cout<<"Sequence: "<<entries.size()<<" frames, "<<r->atlasUploads<<" atlas uploads, "<<r->geometryUploads<<" geometry uploads, "<<r->geometryHits<<" geometry hits, 2 frame slots\n";
    return 0;
}
// One complete frame/scene pair per stdin line; synchronous acknowledgement
// permits the producer to reuse its temporary files without races.
static int streamFrames(int argc,char** argv){
    require(argc>=4,"usage: asvk-render --stream vert.spv frag.spv [--window] [--output file.ppm]");
    bool window=false;const char* output=nullptr;
    for(int i=4;i<argc;i++){
        std::string a=argv[i];if(a=="--window")window=true;
        else if(a=="--output"&&i+1<argc)output=argv[++i];else throw std::runtime_error("unknown stream argument");
    }
    std::unique_ptr<Renderer> r;std::string line;uint64_t count=0;
    while(std::getline(std::cin,line)){
        if(line.empty())continue;
        if(r&&!r->windowOpen())break;
        std::istringstream row(line);std::string f,s,extra;
        require(bool(row>>std::quoted(f)>>std::quoted(s))&&!(row>>extra),"invalid stream entry");
        auto frame=readFrame(f.c_str());auto scene=readScene(s.c_str());sortTransparency(scene,frame.h.view);
        if(!r){r=std::make_unique<Renderer>();r->init(window);r->prepare(scene,1280,800,argv[2],argv[3]);}
        else r->updateGeometry(scene);
        r->drawFrame(frame.h,output);
        std::cout<<"ASVK_FRAME_OK "<<++count<<" "<<r->presentedFrames<<std::endl;
    }
    if(r){r->drain();std::cout<<"Stream: "<<count<<" frames, "<<r->atlasUploads<<" atlas uploads, "<<r->geometryUploads<<" geometry uploads, "<<r->geometryHits<<" geometry hits\n";}
    return 0;
}
int main(int argc,char** argv){try{
    if(argc>=2&&std::string(argv[1])=="--stream")return streamFrames(argc,argv);
    if(argc==6&&std::string(argv[1])=="--sequence")return sequence(argv[2],argv[3],argv[4],argv[5]);
    require(argc>=5&&argc<=9,"usage: asvk-render frame.asvk terrain.vert.spv terrain.frag.spv output.ppm [scene.asvs] [--repeat N]");
    int arg=5;const char* scenePath=nullptr;uint32_t repeat=1;bool window=false;
    if(arg<argc&&std::string(argv[arg]).rfind("--",0)!=0)scenePath=argv[arg++];
    if(arg<argc&&std::string(argv[arg])=="--window"){window=true;++arg;}
    if(arg<argc){
        require(std::string(argv[arg++])=="--repeat"&&arg<argc,"expected --repeat N");
        std::string s=argv[arg++];require(!s.empty()&&s.size()<=3&&s.find_first_not_of("0123456789")==std::string::npos,"invalid repeat count");
        repeat=uint32_t(std::stoul(s));require(repeat>=1&&repeat<=600,"repeat count must be 1..600");
    }
    require(arg==argc,"unexpected arguments");
    auto f=readFrame(argv[1]);auto scene=scenePath?readScene(scenePath):fallbackScene(f);
    Renderer r;r.init(window);r.prepare(scene,1280,800,argv[2],argv[3]);
    auto start=std::chrono::steady_clock::now();
    for(uint32_t i=0;i<repeat;i++)r.drawFrame(f.h,i+1==repeat?argv[4]:nullptr);
    r.drain();
    if(window){std::cout<<"Presented "<<r.presentedFrames<<" swapchain frames\n";require(r.presentedFrames>0,"no frames presented");}
    auto ms=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-start).count();
    std::cout<<"Persistent replay: "<<r.submittedFrames<<" frames, one texture upload, "<<ms<<" ms total (includes final readback)\n";
    return 0;
}catch(const std::exception& e){std::cerr<<e.what()<<"\n";return 1;}}
