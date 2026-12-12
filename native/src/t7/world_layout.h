#pragma once
// Black Ops III (T7, 64-bit Steam build) layouts the memory reader uses.
//
// Sources: the asset type numbers are measured from zm_zod.ff's asset list
// (types 12-16 occur exactly once each, the world assets); the pool table and
// GfxWorld offsets come from Husky/C2M's BlackOps3.cs (GPL-3.0, read, not
// copied), which exports BO3 maps from the same build. Every value is checked
// against the running game before it is trusted: see memory_world.cpp.

#include <cstdint>

namespace w2b::t7::layout
{
    enum class AssetType : std::uint32_t
    {
        XModel = 4,
        Material = 6,
        ClipMap = 12,
        ComWorld = 13,
        GameWorld = 14,
        MapEnts = 15,
        GfxWorld = 16,
    };

    // DB asset pool table, relative to the game image (C2M HuskyUtil.cs, "BlackOps3")
    inline constexpr std::uint64_t assetPools = 0x94073F0;
    // each pool entry: the pool's first asset pointer, item size and counts
    inline constexpr std::uint64_t poolStride = 0x20;
    // the first XModel of a loaded game is the default model
    inline constexpr const char* defaultXModel = "void";

    namespace gfx_world
    {
        inline constexpr std::uint64_t name = 0x00;
        inline constexpr std::uint64_t baseName = 0x08;
        inline constexpr std::uint64_t surfaceCount = 0x18;     // int
        inline constexpr std::uint64_t vertexCount = 0x268;     // int
        inline constexpr std::uint64_t positionBytes = 0x26C;   // int: vertexCount * 12
        inline constexpr std::uint64_t positions = 0x270;       // float[3] per vertex
        inline constexpr std::uint64_t vertexDataBytes = 0x280; // int64
        inline constexpr std::uint64_t vertexData = 0x288;      // VertexData per vertex
        inline constexpr std::uint64_t indexCount = 0x298;      // int64
        inline constexpr std::uint64_t indices = 0x2A0;         // uint16, local to a surface
        inline constexpr std::uint64_t staticModelCount = 0x2FC; // int
        inline constexpr std::uint64_t surfaces = 0x430;
        inline constexpr std::uint64_t staticModels = 0x438;
    } // namespace gfx_world

    // GfxSurface, 96 bytes
    namespace surface
    {
        inline constexpr std::uint64_t stride = 96;
        inline constexpr std::uint64_t positionOffset = 0x0C;   // int: byte offset in the position stream
        inline constexpr std::uint64_t vertexDataOffset = 0x1C; // int: byte offset in the vertex data stream
        inline constexpr std::uint64_t vertexCount = 0x28;      // uint16, 0 on most surfaces: unused (memory_world.cpp SetVertexCounts)
        inline constexpr std::uint64_t triangleCount = 0x2A;    // uint16
        inline constexpr std::uint64_t baseIndex = 0x2C;        // int
        inline constexpr std::uint64_t material = 0x48;         // Material*
    } // namespace surface

    // the vertex data stream: colour RGBA, uv, then 10:10:10 packed normal and tangent
    struct VertexData
    {
        std::uint8_t color[4];
        float uv[2];
        std::uint32_t normal;
        std::uint32_t tangent;
    };
    static_assert(sizeof(VertexData) == 20);

    // GfxStaticModelDrawInst, 0x98 bytes
    namespace static_model
    {
        inline constexpr std::uint64_t stride = 0x98;
        inline constexpr std::uint64_t origin = 0x00; // float[3]
        inline constexpr std::uint64_t axis = 0x0C;   // float[9]
        inline constexpr std::uint64_t scale = 0x30;  // float
        inline constexpr std::uint64_t model = 0x58;  // XModel*
    } // namespace static_model

    // clipMap_t. The field order is codresearch.dev's "Collision Map Asset (BO3)"
    // (2015, 32-bit); the 64-bit offsets and record sizes below were measured on
    // core_frontend and zm_zod: each count sits before its pointer, and each
    // record size equals the distance between consecutive arrays divided by the
    // count.
    namespace clip_map
    {
        inline constexpr std::uint64_t name = 0x00;
        inline constexpr std::uint64_t planeCount = 0x10;        // cplane_s, 20 bytes
        inline constexpr std::uint64_t planes = 0x18;
        inline constexpr std::uint64_t materialCount = 0x20;     // ClipMaterial, 16 bytes
        inline constexpr std::uint64_t materials = 0x28;
        inline constexpr std::uint64_t sideCount = 0x30;         // cbrushside_t, 16 bytes
        inline constexpr std::uint64_t sides = 0x38;
        inline constexpr std::uint64_t leafBrushNodeCount = 0x40; // cLeafBrushNode_s, 24 bytes
        inline constexpr std::uint64_t leafBrushNodes = 0x48;
        inline constexpr std::uint64_t leafBrushCount = 0x50;    // uint16 brush indices
        inline constexpr std::uint64_t leafBrushes = 0x58;
        inline constexpr std::uint64_t brushVertexCount = 0x60;  // float[3]
        inline constexpr std::uint64_t brushVertices = 0x68;
        inline constexpr std::uint64_t brushCount = 0x80;        // uint16
        inline constexpr std::uint64_t brushes = 0x88;           // cbrush_t, 0x70 bytes
        inline constexpr std::uint64_t staticModelCount = 0xA8;
        inline constexpr std::uint64_t leafCount = 0xC8;         // cLeaf_s, 56 bytes
        inline constexpr std::uint64_t leafs = 0xD0;
        inline constexpr std::uint64_t vertexCount = 0xD8;
        inline constexpr std::uint64_t vertices = 0xE0;          // float[3]
        inline constexpr std::uint64_t triangleCount = 0xE8;
        inline constexpr std::uint64_t triangles = 0xF0;         // uint32[3]: 32-bit, unlike T4-T6
        inline constexpr std::uint64_t walkableEdges = 0xF8;     // ((3 * triangles + 31) / 32) * 4 bytes
        inline constexpr std::uint64_t partitionCount = 0x100;   // CollisionPartition, 16 bytes
        inline constexpr std::uint64_t partitions = 0x108;
        inline constexpr std::uint64_t aabbTreeCount = 0x110;    // CollisionAabbTree, 32 bytes
        inline constexpr std::uint64_t aabbTrees = 0x118;
        inline constexpr std::uint64_t modelCount = 0x120;       // cmodel_t, 96 bytes
        inline constexpr std::uint64_t models = 0x128;
    } // namespace clip_map

    struct ClipMaterial
    {
        std::uint64_t name;
        std::int32_t surfaceFlags;
        std::int32_t contentFlags;
    };
    static_assert(sizeof(ClipMaterial) == 16);

    struct BrushSide
    {
        std::uint64_t plane; // cplane_s: normal[3], dist, type, signbits (20 bytes)
        std::int32_t contentFlags;
        std::int32_t surfaceFlags;
    };
    static_assert(sizeof(BrushSide) == 16);

    struct Plane
    {
        float normal[3];
        float distance;
    };

    struct Brush
    {
        float mins[3];
        std::int32_t contents;
        float maxs[3];
        std::uint32_t sideCount;
        std::uint64_t sides;
        std::int32_t axialContentFlags[2][3];
        std::int32_t axialSurfaceFlags[2][3];
        std::uint32_t vertexCount;
        std::uint64_t vertices;
        std::uint64_t unused;
    };
    static_assert(sizeof(Brush) == 0x70);

    struct LeafBrushNode
    {
        std::uint8_t axis;
        std::int16_t leafBrushCount;
        std::int32_t contents;
        union
        {
            std::uint64_t brushes; // uint16* into the leaf brush array, when leafBrushCount > 0
            struct
            {
                float distance;
                float range;
                std::uint16_t childOffset[2];
            } children;
        } data;
    };
    static_assert(sizeof(LeafBrushNode) == 24);

    // cLeaf_s; the field at +0x04 is BO3's extra word (0 on every leaf of both measured maps)
    struct Leaf
    {
        std::uint16_t firstCollAabbIndex;
        std::uint16_t collAabbCount;
        std::int32_t unknown04;
        std::int32_t brushContents;
        std::int32_t terrainContents;
        float mins[3];
        float maxs[3];
        std::int32_t leafBrushNode;
        std::int32_t cluster;
        std::int32_t unknown30;
        std::int32_t unknown34;
    };
    static_assert(sizeof(Leaf) == 56);

    struct Model
    {
        float mins[3];
        float maxs[3];
        float radius;
        std::uint32_t pad;
        std::uint64_t info;
        Leaf leaf;
    };
    static_assert(sizeof(Model) == 96);

    struct Partition
    {
        std::uint8_t triangleCount;
        std::uint8_t pad[3];
        std::int32_t firstTriangle;
        std::int32_t uniqueIndexCount;
        std::int32_t firstUniqueIndex;
    };
    static_assert(sizeof(Partition) == 16);

    struct AabbTree
    {
        float origin[3];
        std::uint16_t materialIndex;
        std::uint16_t childCount;
        float halfSize[3];
        std::int32_t firstChildOrPartition;
    };
    static_assert(sizeof(AabbTree) == 32);

    namespace map_ents
    {
        inline constexpr std::uint64_t name = 0x00;
        inline constexpr std::uint64_t entityString = 0x08;
    } // namespace map_ents

    // Material, 0x2A0 bytes (the type 6 pool's item size), measured on zm_zod's world materials
    namespace material
    {
        inline constexpr std::uint64_t name = 0x00;
        inline constexpr std::uint64_t textureCount = 0x270; // uint8
        inline constexpr std::uint64_t techniqueSet = 0x278; // MaterialTechniqueSet*, its name first
        inline constexpr std::uint64_t textures = 0x280;     // MaterialTextureDef[textureCount]
    } // namespace material

    // MaterialTextureDef, 32 bytes
    namespace material_texture
    {
        inline constexpr std::uint64_t stride = 32;
        inline constexpr std::uint64_t image = 0x00;    // GfxImage*
        inline constexpr std::uint64_t nameHash = 0x08; // uint32: the shader's sampler name
        inline constexpr std::uint64_t semantic = 0x1C; // uint8
    } // namespace material_texture

    // MaterialTextureDef semantic: measured on zm_zod, every i_*_c image is 1 and every i_*_n image 2
    enum class TextureSemantic : std::uint8_t
    {
        other = 0,
        color = 1,
        normal = 2,
    };

    // GfxImage, 0x108 bytes (the type 9 pool's item size). pixelBytes is the resident mip chain: on
    // zm_zod it equals the full chain of width x height in the DXGI format for every sampled image
    namespace image
    {
        // the streamed copies of the image, smallest first; a part with no key is unused. On zm_zod the
        // pixels at +0xD8 are decommitted (MEM_RESERVE) once uploaded, so the pixels come from the xpaks
        inline constexpr std::uint64_t streamedParts = 0x00;
        inline constexpr std::uint64_t streamedPartCount = 4;
        inline constexpr std::uint64_t mipCount = 0xBF;   // uint8
        inline constexpr std::uint64_t width = 0xC0;      // uint16
        inline constexpr std::uint64_t height = 0xC2;     // uint16
        inline constexpr std::uint64_t pixels = 0xD8;     // the mip levels, largest first
        inline constexpr std::uint64_t pixelBytes = 0xE8; // uint32
        inline constexpr std::uint64_t format = 0xF0;     // uint32 DXGI_FORMAT
        inline constexpr std::uint64_t name = 0xF8;
    } // namespace image

    // XModel, 0x188 bytes (the type 4 pool's stride), measured on zm_zod's static models
    namespace xmodel
    {
        inline constexpr std::uint64_t name = 0x00;
        inline constexpr std::uint64_t boneCount = 0x08; // uint8
        inline constexpr std::uint64_t lodCount = 0x40;  // uint32
        inline constexpr std::uint64_t lodMeshes = 0x88; // XModelMesh*[lodCount]
        // -> one { uint64 count; Material** list; ... } per LOD, in lodMeshes' order: p7_barrel_vintage_wood's
        // 2-surface LOD 6 lists mtl_p7_farm_wood_prop_barrel_metal then t7_wwod_planks_micro
        inline constexpr std::uint64_t materials = 0xC8;
        inline constexpr std::uint64_t materialSetStride = 0x18;
    } // namespace xmodel

    // XModelMesh, 0x78 bytes (the type 5 pool's item size): one LOD's surfaces, streamed from the xpaks
    namespace xmodel_mesh
    {
        inline constexpr std::uint64_t name = 0x00;
        inline constexpr std::uint64_t surfaceCount = 0x3C; // uint8: +0x3D is another count (0x701 on p7_zm_zod_signage_devil_lod0)
        inline constexpr std::uint64_t streamedPart = 0x48; // key, offset, size, as GfxStreamedPartInfo +0x08
        inline constexpr std::uint64_t surfaces = 0x68;     // XSurface[surfaceCount]
        inline constexpr std::uint64_t buffers = 0x70;      // XSurfaceBuffers*
    } // namespace xmodel_mesh

    // XSurface, 0x60 bytes. Indices are local to the surface: base vertex 738 and base index 2208 on
    // attach_t7_smg_cqw_ext_mag_01_view's second surface follow the first's 738 vertices and 736 triangles
    namespace xsurface
    {
        inline constexpr std::uint64_t stride = 0x60;
        inline constexpr std::uint64_t vertexCount = 0x04;   // uint16
        inline constexpr std::uint64_t triangleCount = 0x06; // uint16
        inline constexpr std::uint64_t baseVertex = 0x08;    // uint32
        inline constexpr std::uint64_t baseIndex = 0x0C;     // uint32
    } // namespace xsurface

    // the layout of a mesh's decompressed streamed part: uint16 indices from 0, float[3] positions at
    // positionOffset (= the index bytes), then a 16-byte vertex record per vertex at vertexOffset
    // (the positions' end rounded up to 16): uint32 colour, half[2] uv, uint32 normal, uint32 tangent
    // (10:10:10:2 unsigned, *2-1). Measured on aml_gen_hare_showshoe_01_lod0 (40912 bytes) and
    // attach_t7_smg_cqw_ext_mag_01_view
    namespace xsurface_buffers
    {
        inline constexpr std::uint64_t vertexCount = 0x04;    // uint32
        inline constexpr std::uint64_t indexCount = 0x0C;     // uint32
        inline constexpr std::uint64_t data = 0x10;           // the resident copy of a mesh with no streamed part
        inline constexpr std::uint64_t dataBytes = 0x18;      // uint32
        inline constexpr std::uint64_t positionOffset = 0x1C; // uint32
        inline constexpr std::uint64_t vertexOffset = 0x20;   // uint32
        inline constexpr std::uint64_t vertexBytes = 16;
    } // namespace xsurface_buffers

    // GfxStreamedPartInfo, 0x28 bytes; measured on i_mlt_p7_zm_zod_grapple_hint_c, whose keys are the
    // hash-table keys of zm_initial.xpak entries 552 and 5233 with the same sizes
    namespace streamed_part
    {
        inline constexpr std::uint64_t stride = 0x28;
        inline constexpr std::uint64_t width = 0x04;  // uint16
        inline constexpr std::uint64_t height = 0x06; // uint16
        inline constexpr std::uint64_t key = 0x08;    // the xpak hash-table key
        inline constexpr std::uint64_t offset = 0x10; // the file offset of the part's first block header
        inline constexpr std::uint64_t size = 0x18;   // its compressed bytes
    } // namespace streamed_part
} // namespace w2b::t7::layout
