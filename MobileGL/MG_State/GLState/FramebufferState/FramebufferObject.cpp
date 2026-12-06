// MobileGL - MobileGL/MG_State/GLState/FramebufferState/FramebufferObject.cpp
// Copyright (c) 2025-2026 MobileGL-Dev
// Licensed under the GNU Lesser General Public License v3.0:
//   https://www.gnu.org/licenses/gpl-3.0.txt
//   https://www.gnu.org/licenses/lgpl-3.0.txt
// SPDX-License-Identifier: LGPL-3.0-only
// End of Source File Header

#include "FramebufferObject.h"
#include "MG_State/GLState/StateObjectDeathNotice.h"
#include "MG_Util/Types.h"

#include <atomic>
#include <MG_Pipe/PipeMutation.h>

namespace MobileGL::MG_State::GLState {
    // Starts at 1 so a zero-initialized memo slot can never carry a live object's id.
    // Atomic for the same reason as the VAO counter: it costs nothing, and a duplicate
    // id would resurrect exactly the ABA this id exists to kill.
    static std::atomic<Uint64> s_nextFramebufferLifetimeId{1};

    Uint64 FramebufferObject::AllocateLifetimeId() {
        return s_nextFramebufferLifetimeId.fetch_add(1, std::memory_order_relaxed);
    }

    FramebufferObject::~FramebufferObject() {
        // P4a D-I2: A FRAMEBUFFER HAS A HANDLE AND NO WIRE LIFETIME. PipeCalls.def carries
        // resource_destroy and five delete_* rows and NO framebuffer delete, because a
        // framebuffer is not a resource and is not a CSO - it is STATE, and
        // set_framebuffer_state is the only call that names one - and the catalog is closed,
        // so P4a invents no row. The helper is therefore steps 2 and 3 only: the death notice,
        // raised while the handle still resolves (this is the P2 step-e2 announcement that used
        // to stand here alone - the last SharedPtr to this object dropping, not the glDelete*
        // that only marks the name and leaves a still-bound object very much alive), and then
        // the slot.
        //
        // What makes a dangling Fbo unreachable is the frontend's own
        // MarkFramebufferObjectForDeletion path, which already rebinds any slot holding the
        // victim to framebuffer 0; and a RECYCLED framebuffer handle can never be suppressed
        // against its predecessor's record, because Fbo carries Gen and Gen is inside the
        // record's ContentHash.
        MG_Pipe::MGPipeEmitFramebufferDestroyAndFree(m_lifetimeId);
    }

    // FramebufferAttachmentObject
    FramebufferAttachmentObject::FramebufferAttachmentObject(
        const SharedPtr<MG_State::GLState::ITextureObject>& texture, TextureUploadTarget textureUploadTarget, Int level,
        Int layer, Bool layered, Int numViews)
        : m_texture(texture), m_textureUploadTarget(textureUploadTarget), m_textureLevel(level), m_textureLayer(layer),
          m_layered(layered), m_numViews(numViews) {}
    FramebufferAttachmentObject::FramebufferAttachmentObject(const SharedPtr<RenderbufferObject>& renderbuffer)
        : m_renderbuffer(renderbuffer) {}
    FramebufferAttachmentObject::FramebufferAttachmentObject(Bool IsValid)
        : m_texture(nullptr), m_renderbuffer(nullptr) {
        m_isValid = IsValid;
    }

    Bool FramebufferAttachmentObject::IsTexture() const {
        return m_texture != nullptr;
    }

    Bool FramebufferAttachmentObject::IsRenderbuffer() const {
        return m_renderbuffer != nullptr;
    }

    Bool FramebufferAttachmentObject::IsEmpty() const {
        return m_texture == nullptr && m_renderbuffer == nullptr;
    }

    const SharedPtr<MG_State::GLState::ITextureObject>& FramebufferAttachmentObject::GetTexture() const {
        return m_texture;
    }

    const SharedPtr<RenderbufferObject>& FramebufferAttachmentObject::GetRenderbuffer() const {
        return m_renderbuffer;
    }

    Int FramebufferAttachmentObject::GetTextureLevel() const {
        return m_textureLevel;
    }

    Int FramebufferAttachmentObject::GetTextureLayer() const {
        return m_textureLayer;
    }

    Bool FramebufferAttachmentObject::IsLayered() const {
        return m_layered;
    }

    Int FramebufferAttachmentObject::GetNumViews() const {
        return m_numViews;
    }

    TextureUploadTarget FramebufferAttachmentObject::GetTextureUploadTarget() const {
        return m_textureUploadTarget;
    }

    Bool FramebufferAttachmentObject::IsComplete() const {
        if (IsTexture()) {
            if (!m_texture->IsComplete()) return false;
            // GL 4.6 core 9.4.1: a single layer of a three-dimensional, array or cube map array
            // texture must exist, i.e. FRAMEBUFFER_ATTACHMENT_TEXTURE_LAYER has to be smaller than
            // the level's depth / layer count. Attaching it is legal up to the implementation's
            // layer limit (9.2.8), so this is where an out-of-range layer is caught. A cube map
            // array counts layer-faces, which is the depth it was specified with.
            if (!m_layered) {
                const IntVec3 size = GetSize();
                Int layerCount = -1;
                switch (m_texture->GetTarget()) {
                case TextureTarget::Texture1DArray:
                    layerCount = size.y();
                    break;
                case TextureTarget::Texture3D:
                case TextureTarget::Texture2DArray:
                case TextureTarget::Texture2DMultisampleArray:
                case TextureTarget::TextureCubeMapArray:
                    layerCount = size.z();
                    break;
                default:
                    break;
                }
                // GL_OVR_multiview 9.4.1: every view's layer, not only the base one.
                const Int lastLayer = m_textureLayer + std::max<Int>(m_numViews, 1) - 1;
                if (layerCount >= 0 && lastLayer >= layerCount) return false;
            }
            return true;
        } else if (IsRenderbuffer()) {
            Bool complete = m_renderbuffer->IsAllocated();
            return complete;
        }

        return false;
    }

    IntVec3 FramebufferAttachmentObject::GetSize() const {
        if (IsTexture()) {
            MOBILEGL_ASSERT(nullptr != static_cast<MG_State::GLState::TextureObjectMipmap*>(m_texture.get()),
                            "Texture object here should always be an object with mipmap");
            auto textureMipmapObject = static_cast<MG_State::GLState::TextureObjectMipmap*>(m_texture.get());
            TextureUploadTarget resolvedTarget = m_textureUploadTarget;
            if (resolvedTarget == TextureUploadTarget::Unknown) {
                const auto& uploadTargets = m_texture->GetUploadTargets();
                MOBILEGL_ASSERT(!uploadTargets.empty(),
                                "FramebufferAttachmentObject::GetSize: textureId=%u exposes no upload targets",
                                m_texture->GetExternalIndex());
                resolvedTarget = uploadTargets[0];
            }
            return textureMipmapObject->GetMipmapTexelSize(resolvedTarget, m_textureLevel);
        } else if (IsRenderbuffer()) {
            return {m_renderbuffer->GetWidth(), m_renderbuffer->GetHeight(), 1};
        }
        return {0, 0, 0};
    }

    Bool FramebufferAttachmentObject::IsValid() const {
        return m_isValid;
    }

    // FramebufferObject
    FramebufferObject::FramebufferObject(Uint externalIndex)
        : m_externalIndex(externalIndex), m_attachmentVersions{}, m_drawBuffers{} {
        m_attachmentObjects.fill(FramebufferAttachmentObject(false));
        m_drawBuffers.fill(FramebufferAttachmentType::None);
        const FramebufferAttachmentType defaultColorBuffer =
            (externalIndex == 0) ? FramebufferAttachmentType::BackLeft : FramebufferAttachmentType::Color0;
        m_drawBuffers[0] = defaultColorBuffer;
        m_readBuffer = defaultColorBuffer;
        m_attachmentVersions.fill(0);
    }

    void FramebufferObject::AttachTexture(FramebufferAttachmentType type, const SharedPtr<ITextureObject>& texture,
                                          TextureUploadTarget textureUploadTarget, int level, int layer, Bool layered,
                                          int numViews) {
        m_attachmentObjects[static_cast<SizeT>(type)] =
            FramebufferAttachmentObject(texture, textureUploadTarget, level, layer, layered, numViews);
        BumpAttachmentVersion(type);
    }

    void FramebufferObject::AttachRenderbuffer(FramebufferAttachmentType type,
                                               const SharedPtr<RenderbufferObject>& renderbuffer) {
        m_attachmentObjects[static_cast<SizeT>(type)] = FramebufferAttachmentObject(renderbuffer);
        BumpAttachmentVersion(type);
    }

    void FramebufferObject::Detach(FramebufferAttachmentType type) {
        m_attachmentObjects[static_cast<SizeT>(type)] = FramebufferAttachmentObject(false);
        BumpAttachmentVersion(type);
    }

    const FramebufferAttachmentObject& FramebufferObject::GetAttachment(FramebufferAttachmentType type) const {
        return m_attachmentObjects[static_cast<SizeT>(type)];
    }

    const FramebufferObject::FramebufferAttachmentObjectArray& FramebufferObject::GetAllAttachmentObjects() const {
        return m_attachmentObjects;
    }

    Bool FramebufferObject::CheckCompleteness() const {
        if (m_attachmentObjects.empty()) {
            return false;
        }

        Int width = -1, height = -1;
        Int validAttachmentCount = 0;
        for (const auto& attachmentObject : m_attachmentObjects) {
            if (!attachmentObject.IsValid()) continue;

            ++validAttachmentCount;
            const auto& attachment = attachmentObject;
            auto attachmentSize = attachment.GetSize();
            Int w = attachmentSize.x();
            Int h = attachmentSize.y();

            if (width == -1) {
                width = w;
                height = h;
            } else if (width != w || height != h) {
                return false;
            }

            if (!attachment.IsComplete()) {
                return false;
            }
        }

        if (validAttachmentCount == 0) return false;
        return !HasLayerTargetMismatch() && !HasViewTargetMismatch();
    }

    Bool FramebufferObject::HasViewTargetMismatch() const {
        Bool seen = false;
        Int numViews = 0;
        for (const auto& attachment : m_attachmentObjects) {
            if (!attachment.IsValid() || attachment.IsEmpty()) continue;
            const Int views = attachment.IsTexture() ? attachment.GetNumViews() : 0;
            if (seen && views != numViews) return true;
            seen = true;
            numViews = views;
        }
        return false;
    }

    Bool FramebufferObject::IsMultiview() const {
        if (!m_viewInfoValid) ComputeViewInfo();
        return m_viewInfoMultiview;
    }

    Int FramebufferObject::GetViewCount() const {
        if (!m_viewInfoValid) ComputeViewInfo();
        return m_viewInfoCount;
    }

    void FramebufferObject::ComputeViewInfo() const {
        m_viewInfoMultiview = false;
        for (const auto& attachment : m_attachmentObjects) {
            if (attachment.IsValid() && attachment.IsTexture() && attachment.IsMultiview()) m_viewInfoMultiview = true;
        }
        m_viewInfoCount = [this] {
            Int numViews = 0;
            for (const auto& attachment : m_attachmentObjects) {
                if (!attachment.IsValid() || attachment.IsEmpty()) continue;
                const Int views = attachment.IsTexture() ? attachment.GetNumViews() : 0;
                if (views == 0) return 1;
                if (numViews != 0 && views != numViews) return 1;
                numViews = views;
            }
            return std::max<Int>(numViews, 1);
        }();
        m_viewInfoValid = true;
    }

    Bool FramebufferObject::HasLayerTargetMismatch() const {
        Bool anyLayered = false;
        Bool anyNonLayered = false;
        TextureTarget layeredColorTarget = TextureTarget::Unknown;
        Bool colorTargetsDiffer = false;
        for (SizeT index = 0; index < m_attachmentObjects.size(); ++index) {
            const auto& attachment = m_attachmentObjects[index];
            if (!attachment.IsValid() || attachment.IsEmpty()) continue;
            // A renderbuffer is never layered.
            const Bool layered = attachment.IsTexture() && attachment.IsLayered();
            (layered ? anyLayered : anyNonLayered) = true;

            const auto type = static_cast<FramebufferAttachmentType>(index);
            if (!layered || type < FramebufferAttachmentType::Color0 || type > FramebufferAttachmentType::ColorMax) {
                continue;
            }
            const TextureTarget target = attachment.GetTexture()->GetTarget();
            if (layeredColorTarget == TextureTarget::Unknown) {
                layeredColorTarget = target;
            } else if (layeredColorTarget != target) {
                colorTargetsDiffer = true;
            }
        }
        return anyLayered && (anyNonLayered || colorTargetsDiffer);
    }

    void FramebufferObject::SetDrawBuffer(Uint index, FramebufferAttachmentType buffer) {
        if (m_drawBuffers[index] == buffer) return;
        m_drawBuffers[index] = buffer;
        BumpAttachmentVersion(buffer);
    }

    const FramebufferObject::FramebufferAttachmentArray& FramebufferObject::GetDrawBuffers() const {
        return m_drawBuffers;
    }

    void FramebufferObject::SetReadBuffer(FramebufferAttachmentType buf) {
        if (m_readBuffer == buf) return;
        m_readBuffer = buf;
        ++m_objectVersion;
        MGP_NOTE_AGGREGATE(FramebufferAttachment);
    }

    Uint FramebufferObject::GetExternalIndex() const {
        return m_externalIndex;
    }

#define MOBILEGL_DEFINE_FRAMEBUFFER_DEFAULT_SETTER(name, member, type)                                                 \
    void FramebufferObject::Set##name(type value) {                                                                    \
        if (member == value) return;                                                                                   \
        member = value;                                                                                                \
        ++m_objectVersion;                                                                                             \
        MGP_NOTE_AGGREGATE(FramebufferAttachment);                                                                     \
    }

    MOBILEGL_DEFINE_FRAMEBUFFER_DEFAULT_SETTER(DefaultWidth, m_defaultWidth, Int)
    MOBILEGL_DEFINE_FRAMEBUFFER_DEFAULT_SETTER(DefaultHeight, m_defaultHeight, Int)
    MOBILEGL_DEFINE_FRAMEBUFFER_DEFAULT_SETTER(DefaultLayers, m_defaultLayers, Int)
    MOBILEGL_DEFINE_FRAMEBUFFER_DEFAULT_SETTER(DefaultSamples, m_defaultSamples, Int)
    MOBILEGL_DEFINE_FRAMEBUFFER_DEFAULT_SETTER(DefaultFixedSampleLocations, m_defaultFixedSampleLocations, Bool)
#undef MOBILEGL_DEFINE_FRAMEBUFFER_DEFAULT_SETTER

    void FramebufferObject::BumpAttachmentVersion(FramebufferAttachmentType type) {
        m_viewInfoValid = false;
        ++m_attachmentVersions[static_cast<SizeT>(type)];
        ++m_objectVersion;
        MGP_NOTE_AGGREGATE(FramebufferAttachment);
    }
} // namespace MobileGL::MG_State::GLState
