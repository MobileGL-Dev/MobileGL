// MobileGL - MobileGL/MG_Util/Converters/GLToMG/TextureEnumConverter.h
// Copyright (c) 2025-2027 MobileGL-Dev
// Licensed under the GNU Lesser General Public License v3.0:
//   https://www.gnu.org/licenses/gpl-3.0.txt
//   https://www.gnu.org/licenses/lgpl-3.0.txt
// SPDX-License-Identifier: LGPL-3.0-only
// End of Source File Header

#pragma once
#include <Includes.h>
#include <MG_State/GLState/TextureState/TextureObject.h>

namespace MobileGL {
    namespace MG_Util {
        TextureTarget ConvertGLEnumToTextureTarget(GLenum target);
        TextureInputFormat ConvertGLEnumToTextureInputFormat(GLenum format);
        TextureInternalFormat ConvertGLEnumToTextureInternalFormat(GLenum internalformat);
        TexturePixelDataType ConvertGLEnumToTexturePixelDataType(GLenum type);
        TextureUploadTarget ConvertGLEnumToTextureUploadTarget(GLenum target);
        SamplerFilterMode ConvertGLEnumToSamplerFilterMode(GLenum value);
        SamplerMipmapMode ConvertGLEnumToSamplerMipmapMode(GLenum value);
        SamplerWrapMode ConvertGLEnumToSamplerWrapMode(GLenum value);
        SamplerCompareMode ConvertGLEnumToSamplerCompareMode(GLenum value);
        SamplerCompareFunc ConvertGLEnumToSamplerCompareFunc(GLenum value);
        TextureSwizzleParam ConvertGLEnumToTextureSwizzleParam(GLenum value);
        TextureSwizzleParam ConvertGLEnumPnameToTextureSwizzleParam(GLenum value);
    } // namespace MG_Util
} // namespace MobileGL