// MobileGL - MobileGL/MG_State/GLState/FramebufferState/FramebufferObject.h
// Copyright (c) 2025-2026 MobileGL-Dev
// Licensed under the GNU Lesser General Public License v3.0:
//   https://www.gnu.org/licenses/gpl-3.0.txt
//   https://www.gnu.org/licenses/lgpl-3.0.txt
// SPDX-License-Identifier: LGPL-3.0-only
// End of Source File Header

#pragma once
#include "MG_Util/Types.h"
#include <Includes.h>
#include <MG_State/GLState/TextureState/TextureObject.h>
#include <MG_State/GLState/RenderbufferState/RenderbufferObject.h>
#include <MG_Pipe/MGPipeValueTypes.h>

namespace MobileGL {
    enum class FramebufferTarget {
        Draw,
        Read,
        FramebufferTargetCount,
        Unknown = -1
    };

    enum class FramebufferAttachmentType {
        None,

        FrontLeft,
        FrontRight,
        BackLeft,
        BackRight,

        Depth,
        Stencil,

        Color0,
        Color1,
        Color2,
        Color3,
        Color4,
        Color5,
        Color6,
        Color7,
        Color8,
        Color9,
        Color10,
        Color11,
        Color12,
        Color13,
        Color14,
        Color15,
        Color16,
        Color17,
        Color18,
        Color19,
        Color20,
        Color21,
        Color22,
        Color23,
        Color24,
        Color25,
        Color26,
        Color27,
        Color28,
        Color29,
        Color30,
        Color31,
        ColorMax = Color31,

        FramebufferAttachmentTypeCount,
        Unknown = -1
    };

    namespace MG_State::GLState {
        class FramebufferAttachmentObject {
        public:
            explicit FramebufferAttachmentObject(const SharedPtr<MG_State::GLState::ITextureObject>& texture,
                                                 TextureUploadTarget textureUploadTarget, Int level = 0, Int layer = 0,
                                                 Bool layered = false, Int numViews = 0);
            explicit FramebufferAttachmentObject(const SharedPtr<RenderbufferObject>& renderbuffer);
            explicit FramebufferAttachmentObject(Bool IsValid = true);

            Bool IsTexture() const;
            Bool IsRenderbuffer() const;
            Bool IsEmpty() const;
            const SharedPtr<MG_State::GLState::ITextureObject>& GetTexture() const;
            const SharedPtr<RenderbufferObject>& GetRenderbuffer() const;
            Int GetTextureLevel() const;
            Int GetTextureLayer() const;
            Bool IsLayered() const;
            // GL_OVR_multiview: the attachment renders views [layer, layer + numViews) of a 2D
            // array texture, one per view. Zero for every attachment that is not multiview.
            Int GetNumViews() const;
            Bool IsMultiview() const { return m_numViews > 0; }
            TextureUploadTarget GetTextureUploadTarget() const;
            Bool IsComplete() const;
            IntVec3 GetSize() const;
            Bool IsValid() const;

        private:
            SharedPtr<MG_State::GLState::ITextureObject> m_texture = nullptr;
            SharedPtr<RenderbufferObject> m_renderbuffer = nullptr;
            TextureUploadTarget m_textureUploadTarget = TextureUploadTarget::Unknown;
            Int m_textureLevel = 0;
            Int m_textureLayer = 0;
            Bool m_layered = false;
            Int m_numViews = 0;
            Bool m_isValid = true;
        };

        class FramebufferObject {
        public:
            static constexpr Uint MAX_DRAW_BUFFERS = MobileGL::kMGMaxDrawBuffers;

            using TargetEnum = FramebufferTarget;
            using FramebufferAttachmentObjectArray =
                Array<FramebufferAttachmentObject,
                      static_cast<SizeT>(FramebufferAttachmentType::FramebufferAttachmentTypeCount)>;
            using FramebufferAttachmentArray = Array<FramebufferAttachmentType, MAX_DRAW_BUFFERS>;
            using FramebufferAttachmentVersionArray =
                Array<Uint16, static_cast<SizeT>(FramebufferAttachmentType::FramebufferAttachmentTypeCount)>;

            FramebufferObject(Uint externalIndex);
            // P2 step e2. Out of line, and declared only where there is a notice to raise:
            // in a pull build this class keeps its implicit destructor, which is what keeps
            // the pull build's symbol set byte-for-byte the pre-P2 one (G1).
            ~FramebufferObject();

            void AttachTexture(FramebufferAttachmentType type, const SharedPtr<ITextureObject>& texture,
                               TextureUploadTarget textureUploadTarget = TextureUploadTarget::Unknown, int level = 0,
                               int layer = 0, Bool layered = false, int numViews = 0);
            void AttachRenderbuffer(FramebufferAttachmentType type, const SharedPtr<RenderbufferObject>& renderbuffer);
            void Detach(FramebufferAttachmentType type);
            const FramebufferAttachmentObject& GetAttachment(FramebufferAttachmentType type) const;
            const FramebufferAttachmentObjectArray& GetAllAttachmentObjects() const;
            Bool CheckCompleteness() const;
            // GL 4.6 core 9.4.2 FRAMEBUFFER_INCOMPLETE_LAYER_TARGETS: some populated attachment is
            // layered while another is not, or the layered color attachments come from textures of
            // different targets. CheckCompleteness() includes it; this tells the status apart.
            Bool HasLayerTargetMismatch() const;
            // GL_OVR_multiview's FRAMEBUFFER_INCOMPLETE_VIEW_TARGETS_OVR: the populated attachments
            // do not all have the same number of views. An attachment that is not multiview does
            // not match a multiview one, whatever its view count. CheckCompleteness() includes it.
            Bool HasViewTargetMismatch() const;
            // The number of views a draw into this framebuffer renders: the multiview attachments'
            // common count, or 1 when no attachment is multiview (or the counts disagree, which
            // leaves the framebuffer incomplete anyway).
            Int GetViewCount() const;
            // Whether any populated attachment is a multiview one. A multiview framebuffer with a
            // single view still takes the multiview draw rules.
            Bool IsMultiview() const;
            // aka. `buffer` as in glDrawBuffers/glReadBuffers
            void SetDrawBuffer(Uint index, FramebufferAttachmentType buffer);
            const FramebufferAttachmentArray& GetDrawBuffers() const;
            void SetReadBuffer(FramebufferAttachmentType buf);
            FramebufferAttachmentType GetReadBuffer() const { return m_readBuffer; }

            // GL_ARB_framebuffer_no_attachments state (GL 4.6 core table 23.24). The shape a
            // framebuffer with no attachments would rasterize at; all zero / FALSE until set.
            Int GetDefaultWidth() const { return m_defaultWidth; }
            Int GetDefaultHeight() const { return m_defaultHeight; }
            Int GetDefaultLayers() const { return m_defaultLayers; }
            Int GetDefaultSamples() const { return m_defaultSamples; }
            Bool GetDefaultFixedSampleLocations() const { return m_defaultFixedSampleLocations; }
            void SetDefaultWidth(Int value);
            void SetDefaultHeight(Int value);
            void SetDefaultLayers(Int value);
            void SetDefaultSamples(Int value);
            void SetDefaultFixedSampleLocations(Bool value);

            FramebufferAttachmentVersionArray GetAllFramebufferAttachmentVersions() const {
                return m_attachmentVersions;
            }

            Uint16 GetObjectVersion() const { return m_objectVersion; }

            // Globally-unique, never-reused id for THIS object's lifetime - the same
            // contract as VertexArrayObject::GetLifetimeId(), and needed for the same
            // reason: neither the GL name nor the heap address can tell a
            // deleted-and-recreated framebuffer from the original, and m_objectVersion
            // starts at 0 for every new object, so a backend memo keyed on
            // (pointer, version) alone would silently inherit the dead object's entry
            // (see VkRenderPassManager's per-draw fast-path memo).
            Uint64 GetLifetimeId() const { return m_lifetimeId; }

            Uint GetExternalIndex() const;
            Bool IsDefaultFramebuffer() const { return m_externalIndex == 0; }

        private:
            static Uint64 AllocateLifetimeId();

            void BumpAttachmentVersion(FramebufferAttachmentType type);

            const Uint m_externalIndex = 0;
            const Uint64 m_lifetimeId = AllocateLifetimeId();
            FramebufferAttachmentObjectArray m_attachmentObjects;
            // GetViewCount and IsMultiview read only m_attachmentObjects, which changes only
            // through BumpAttachmentVersion's callers: their answers are kept until then, since
            // every draw asks (multiview validation).
            void ComputeViewInfo() const;
            mutable Bool m_viewInfoValid = false;
            mutable Bool m_viewInfoMultiview = false;
            mutable Int m_viewInfoCount = 1;
            FramebufferAttachmentVersionArray m_attachmentVersions;

            FramebufferAttachmentArray m_drawBuffers; // Probably no versioning needed for this, just check equality
            FramebufferAttachmentType m_readBuffer = FramebufferAttachmentType::None;

            Int m_defaultWidth = 0;
            Int m_defaultHeight = 0;
            Int m_defaultLayers = 0;
            Int m_defaultSamples = 0;
            Bool m_defaultFixedSampleLocations = false;

            // This version will bump when draw/read buffer changes (by `glDrawBuffer(s)`/`glReadBuffer`)
            Uint16 m_objectVersion = 0;
        };

    } // namespace MG_State::GLState
} // namespace MobileGL
