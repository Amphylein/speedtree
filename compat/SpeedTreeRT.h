#pragma once
// Source-level adapter for the existing Metin2 CPU-card, static-lighting,
// no-wind renderer. Not a binary-compatible SDK replacement.
#include "SpeedTree41Native.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <limits>
#include <memory>
#include <stdexcept>
#include <string>
#include <vector>

class AmphyLegacySpeedTreeRT
{
    using Native = CSpeedTreeRT;
    std::unique_ptr<Native> tree_;
    unsigned int rockingGroups_ = 1;
    size_t cardCount_ = 0;
    inline static thread_local std::string error_;
    static constexpr int limit_ = 65535;
    static const char* text(const char* p) { return p ? p : ""; }
    static bool validAlpha(float a) { return std::isfinite(a) && a < 255.0f; }

public:
    using ECollisionObjectType = Native::ECollisionObjectType;
    using ELightingMethod = Native::ELightingMethod;
    using EWindMethod = Native::EWindMethod;
    static constexpr auto LIGHT_STATIC = Native::LIGHT_STATIC;
    static constexpr auto LIGHT_DYNAMIC = Native::LIGHT_DYNAMIC;
    static constexpr auto WIND_NONE = Native::WIND_NONE;
    static constexpr auto WIND_CPU = Native::WIND_CPU;
    static constexpr auto WIND_GPU = Native::WIND_GPU;
    static constexpr auto CO_SPHERE = Native::CO_SPHERE;
    static constexpr auto CO_BOX = Native::CO_BOX;
    // Legacy Metin2 calls the radius/height shape a cylinder. This mapping
    // preserves that historical render-wrapper contract, not capsule physics.
    static constexpr auto CO_CYLINDER = Native::CO_CAPSULE;
    static constexpr auto CO_CAPSULE = Native::CO_CAPSULE;

    struct STextures
    {
        std::string branch, composite, shadow;
        const char* m_pBranchTextureFilename = "";
        const char* m_pCompositeFilename = nullptr;
        const char* m_pSelfShadowFilename = nullptr;
    };

    struct SGeometry
    {
        struct SIndexed
        {
            unsigned short m_usVertexCount = 0, m_usNumStrips = 0;
            int m_nDiscreteLodLevel = -1;
            const float* m_pCoords = nullptr;
            const unsigned int* m_pColors = nullptr;
            const float* m_pTexCoords0 = nullptr;
            const float* m_pTexCoords1 = nullptr;
            std::array<unsigned short, 1> lengths{};
            std::array<const unsigned short*, 1> strips{};
            const unsigned short* m_pStripLengths = lengths.data();
            const unsigned short* const* m_pStrips = strips.data();
            const int*** cachedSource = nullptr;
            std::vector<std::vector<unsigned short>> lodIndices;
            std::vector<float> noShadow;
        };
        struct SLeaf
        {
            bool m_bIsActive = false;
            unsigned short m_usLeafCount = 0;
            int m_nDiscreteLodLevel = -1;
            float m_fAlphaTestValue = 255.0f;
            const float* m_pCenterCoords = nullptr;
            const unsigned int* m_pColors = nullptr;
            const float* const* m_pLeafMapCoords = nullptr;
            const float* const* m_pLeafMapTexCoords = nullptr;
            std::vector<unsigned int> colors;
            std::vector<const float*> coords, texCoords;
        };
        struct SBillboard
        {
            bool m_bIsActive = false;
            float m_fAlphaTestValue = 255.0f;
            const float* m_pCoords = nullptr;
            const float* m_pTexCoords = nullptr;
        };
        SIndexed m_sBranches, m_sFronds;
        SLeaf m_sLeaves0, m_sLeaves1;
        SBillboard m_sBillboard0, m_sBillboard1;
        float m_fBranchAlphaTestValue = 0.0f;
        float m_fFrondAlphaTestValue = 0.0f;
        Native::SGeometry native;
        SGeometry() = default;
        SGeometry(const SGeometry&) = delete;
        SGeometry& operator=(const SGeometry&) = delete;
    };

private:
    // Preserve all strips, including the winding parity of each strip.
    static void indexed(const Native::SGeometry::SIndexed& in,
                        SGeometry::SIndexed& out, int lod)
    {
        if (in.m_nNumVertices < 0 || in.m_nNumVertices > limit_ ||
            in.m_nNumLods < 0 || in.m_nNumLods > limit_)
            throw std::runtime_error("Legacy 16-bit indexed geometry limit exceeded");
        out.m_usVertexCount = static_cast<unsigned short>(in.m_nNumVertices);
        out.m_pCoords = in.m_pCoords;
        out.m_pColors = in.m_pColors;
        out.m_pTexCoords0 = in.m_pTexCoords[Native::TL_DIFFUSE];
        if (in.m_nNumVertices == 0)
        {
            out.m_usNumStrips = 0;
            out.m_nDiscreteLodLevel = -1;
            out.lengths[0] = 0; out.strips[0] = nullptr;
            return;
        }
        if (in.m_nNumVertices && (!out.m_pCoords || !out.m_pColors || !out.m_pTexCoords0))
            throw std::runtime_error("Missing legacy vertex attributes");
        if (out.cachedSource != in.m_pStrips ||
            out.lodIndices.size() != static_cast<size_t>(in.m_nNumLods))
        {
            out.lodIndices.clear();
            out.lodIndices.resize(static_cast<size_t>(in.m_nNumLods));
            for (int l=0; l<in.m_nNumLods; ++l)
            {
                if (!in.m_pNumStrips || in.m_pNumStrips[l] < 0)
                    throw std::runtime_error("Missing strip counts");
                auto& dst = out.lodIndices[l];
                const int num = in.m_pNumStrips[l];
                if (num && (!in.m_pStripLengths || !in.m_pStrips ||
                            !in.m_pStripLengths[l] || !in.m_pStrips[l]))
                    throw std::runtime_error("Missing strip data");
                for (int s=0; s<num; ++s)
                {
                    const int count = in.m_pStripLengths[l][s];
                    if (count < 0 || count > limit_ || (count && !in.m_pStrips[l][s]))
                        throw std::runtime_error("Invalid strip length");
                    if (count < 3) continue;
                    const int* src = in.m_pStrips[l][s];
                    for (int i=0; i<count; ++i)
                        if (src[i]<0 || src[i]>=in.m_nNumVertices)
                            throw std::runtime_error("Invalid strip index");
                    if (!dst.empty())
                    {
                        const bool odd = dst.size() % 2 != 0;
                        const auto last = dst.back();
                        dst.push_back(last);
                        dst.push_back(static_cast<unsigned short>(src[0]));
                        if (odd) dst.push_back(static_cast<unsigned short>(src[0]));
                    }
                    if (dst.size() + static_cast<size_t>(count) > limit_)
                        throw std::runtime_error("Legacy strip exceeds 16-bit count");
                    for (int i=0; i<count; ++i)
                        dst.push_back(static_cast<unsigned short>(src[i]));
                }
            }
            out.cachedSource = in.m_pStrips;
        }
        // The legacy fixed-function renderer requires a second UV channel
        // even when a model has no projected shadow texture.
        out.m_pTexCoords1 = in.m_pTexCoords[Native::TL_SHADOW];
        if (!out.m_pTexCoords1 && in.m_nNumVertices)
        {
            out.noShadow.resize(static_cast<size_t>(in.m_nNumVertices)*2,0.0f);
            out.m_pTexCoords1 = out.noShadow.data();
        }
        out.m_usNumStrips = 0;
        out.m_nDiscreteLodLevel = -1;
        out.lengths[0] = 0; out.strips[0] = nullptr;
        if (lod >= 0 && lod < in.m_nNumLods)
        {
            auto& indices = out.lodIndices[lod];
            out.m_nDiscreteLodLevel = lod;
            if (!indices.empty())
            {
                out.m_usNumStrips = 1;
                out.lengths[0] = static_cast<unsigned short>(indices.size());
                out.strips[0] = indices.data();
            }
        }
    }

    void leaf(const Native::SGeometry& in, SGeometry::SLeaf& out, int lod, float alpha)
    {
        out.m_bIsActive = false; out.m_usLeafCount = 0; out.m_nDiscreteLodLevel = -1;
        out.m_fAlphaTestValue = alpha;
        if (lod < 0 || lod >= in.m_nNumLeafLods) return;
        if (!in.m_pLeaves) throw std::runtime_error("Missing leaf LOD table");
        const auto& src = in.m_pLeaves[lod];
        if (src.m_nNumLeaves < 0 || src.m_nNumLeaves > limit_)
            throw std::runtime_error("Legacy leaf count exceeded");
        out.m_nDiscreteLodLevel = lod;
        out.m_usLeafCount = static_cast<unsigned short>(src.m_nNumLeaves);
        out.m_pCenterCoords = src.m_pCenterCoords;
        if (!src.m_nNumLeaves) return;
        if (!src.m_pCards || !src.m_pLeafCardIndices || !src.m_pColors || !src.m_pCenterCoords)
            throw std::runtime_error("Missing leaf attributes");
        out.colors.resize(src.m_nNumLeaves);
        out.coords.resize(src.m_nNumLeaves);
        out.texCoords.resize(src.m_nNumLeaves);
        for (int i=0; i<src.m_nNumLeaves; ++i)
        {
            const size_t idx = src.m_pLeafCardIndices[i];
            if (idx >= cardCount_) throw std::runtime_error("Leaf card index out of range");
            const auto& card = src.m_pCards[idx];
            if (card.m_pMesh) throw std::runtime_error("Mesh leaves require a separate renderer");
            if (!card.m_pCoords || !card.m_pTexCoords)
                throw std::runtime_error("Missing leaf card data");
            // Old renderer accepts one static color per quad, not per corner.
            out.colors[i] = src.m_pColors[4ull*i];
            out.coords[i] = card.m_pCoords;
            out.texCoords[i] = card.m_pTexCoords;
        }
        out.m_pColors = out.colors.data();
        out.m_pLeafMapCoords = out.coords.data();
        out.m_pLeafMapTexCoords = out.texCoords.data();
        out.m_bIsActive = validAlpha(alpha);
    }

    explicit AmphyLegacySpeedTreeRT(Native* native, unsigned int rocking, size_t cards)
        : tree_(native), rockingGroups_(rocking), cardCount_(cards) {}
public:
    AmphyLegacySpeedTreeRT() : tree_(new Native) {}
    static const char* GetCurrentError() { return error_.empty() ? Native::GetCurrentError() : error_.c_str(); }
    bool LoadTree(const char* file) { error_.clear(); return file && tree_->LoadTree(file); }
    bool LoadTree(const unsigned char* bytes, unsigned int size) { error_.clear(); return bytes && size && tree_->LoadTree(bytes,size); }
    bool Compute(const float* transform=nullptr, unsigned int seed=1, bool composite=true)
    {
        error_.clear();
        if (!tree_->Compute(transform,seed,composite)) return false;
        try
        {
            Native::SMapBank maps;
            tree_->GetMapBank(maps);
            cardCount_ = static_cast<size_t>(maps.m_uiNumLeafMaps)*2*rockingGroups_;
            const std::string compositeName = maps.m_pCompositeMaps ? text(maps.m_pCompositeMaps[Native::TL_DIFFUSE]) : "";
            const std::string billboardName = maps.m_pBillboardMaps ? text(maps.m_pBillboardMaps[Native::TL_DIFFUSE]) : "";
            if (!billboardName.empty() && billboardName != compositeName)
                throw std::runtime_error("Separate billboard texture requires renderer extension");
            SGeometry geo;
            tree_->GetGeometry(geo.native, SpeedTree_BranchGeometry|SpeedTree_FrondGeometry);
            indexed(geo.native.m_sBranches,geo.m_sBranches,0);
            indexed(geo.native.m_sFronds,geo.m_sFronds,0);
            for (const auto* part : {&geo.m_sBranches,&geo.m_sFronds})
                if (part->m_usVertexCount && (part->m_usVertexCount<3 || !part->m_usNumStrips))
                    throw std::runtime_error("Legacy renderer needs a nonempty highest-LOD strip");
            tree_->UpdateLeafCards(geo.native);
            if (geo.native.m_nNumLeafLods < 0 || geo.native.m_nNumLeafLods > limit_)
                throw std::runtime_error("Legacy leaf LOD count exceeded");
            for (int i=0; i<geo.native.m_nNumLeafLods; ++i)
                leaf(geo.native,geo.m_sLeaves0,i,0.0f);
            return true;
        }
        catch (const std::exception& e) { error_ = e.what(); return false; }
    }

    void GetGeometry(SGeometry& g, unsigned int mask=SpeedTree_AllGeometry,
                     int branchLod=-1,int frondLod=-1,int leafLod=-1)
    {
        Native::SLodValues lod;
        tree_->GetLodValues(lod);
        tree_->GetGeometry(g.native,mask & ~SpeedTree_LeafGeometry);
        if (mask & SpeedTree_BranchGeometry)
        {
            indexed(g.native.m_sBranches,g.m_sBranches,branchLod>=0?branchLod:lod.m_nBranchActiveLod);
            g.m_fBranchAlphaTestValue=lod.m_fBranchAlphaTestValue;
        }
        if (mask & SpeedTree_FrondGeometry)
        {
            indexed(g.native.m_sFronds,g.m_sFronds,frondLod>=0?frondLod:lod.m_nFrondActiveLod);
            g.m_fFrondAlphaTestValue=lod.m_fFrondAlphaTestValue;
        }
        if (mask & SpeedTree_LeafGeometry)
        {
            tree_->UpdateLeafCards(g.native);
            leaf(g.native,g.m_sLeaves0,leafLod>=0?leafLod:lod.m_anLeafActiveLods[0],
                 leafLod>=0?0.0f:lod.m_afLeafAlphaTestValues[0]);
            leaf(g.native,g.m_sLeaves1,leafLod>=0?-1:lod.m_anLeafActiveLods[1],lod.m_afLeafAlphaTestValues[1]);
        }
        if (mask & SpeedTree_BillboardGeometry)
        {
            tree_->UpdateBillboardGeometry(g.native);
            const auto& b = g.native.m_s360Billboard;
            for (int i=0;i<2;++i)
            {
                auto& dst=i?g.m_sBillboard1:g.m_sBillboard0;
                dst.m_pCoords=b.m_pCoords; dst.m_pTexCoords=b.m_pTexCoords[i];
                dst.m_fAlphaTestValue=b.m_afAlphaTestValues[i];
                dst.m_bIsActive=dst.m_pCoords && dst.m_pTexCoords && validAlpha(dst.m_fAlphaTestValue);
            }
        }
    }

    void GetTextures(STextures& t) const
    {
        Native::SMapBank maps; tree_->GetMapBank(maps);
        t.branch=maps.m_pBranchMaps?text(maps.m_pBranchMaps[Native::TL_DIFFUSE]):"";
        t.composite=maps.m_pCompositeMaps?text(maps.m_pCompositeMaps[Native::TL_DIFFUSE]):"";
        t.shadow=text(maps.m_pSelfShadowMap);
        t.m_pBranchTextureFilename=t.branch.c_str();
        t.m_pCompositeFilename=t.composite.empty()?nullptr:t.composite.c_str();
        t.m_pSelfShadowFilename=t.shadow.empty()?nullptr:t.shadow.c_str();
    }
    AmphyLegacySpeedTreeRT* MakeInstance()
    {
        Native* n=tree_->MakeInstance();
        if (!n) return nullptr;
        std::unique_ptr<Native> hold(n);
        auto* instance=new AmphyLegacySpeedTreeRT(hold.release(),rockingGroups_,cardCount_);
        return instance;
    }
    void SetBranchLightingMethod(ELightingMethod x) { tree_->SetBranchLightingMethod(x); }
    void SetFrondLightingMethod(ELightingMethod x) { tree_->SetFrondLightingMethod(x); }
    void SetLeafLightingMethod(ELightingMethod x) { tree_->SetLeafLightingMethod(x); }
    void SetBranchWindMethod(EWindMethod x) { tree_->SetBranchWindMethod(x); }
    void SetFrondWindMethod(EWindMethod x) { tree_->SetFrondWindMethod(x); }
    void SetLeafWindMethod(EWindMethod x) { tree_->SetLeafWindMethod(x); }
    void SetNumLeafRockingGroups(unsigned int x) { rockingGroups_=x; tree_->SetNumLeafRockingGroups(x); }
    void SetTreeSize(float x,float y=0) { tree_->SetTreeSize(x,y); }
    void GetTreeSize(float& x,float& y) const { tree_->GetTreeSize(x,y); }
    void GetBoundingBox(float* p) const { tree_->GetBoundingBox(p); }
    void SetTreePosition(float x,float y,float z) { tree_->SetTreePosition(x,y,z); }
    const float* GetTreePosition() const { return tree_->GetTreePosition(); }
    void SetLeafRockingState(bool x) { tree_->SetLeafRockingState(x); }
    const float* GetBranchMaterial() const { return tree_->GetBranchMaterial(); }
    const float* GetFrondMaterial() const { return tree_->GetFrondMaterial(); }
    const float* GetLeafMaterial() const { return tree_->GetLeafMaterial(); }
    float GetLeafLightingAdjustment() const { return tree_->GetLeafLightingAdjustment(); }
    void SetLodLevel(float x) { tree_->SetLodLevel(x); }
    float GetLodLevel() const { return tree_->GetLodLevel(); }
    void ComputeLodLevel() { tree_->ComputeLodLevel(); }
    void SetLodLimits(float a,float b) { tree_->SetLodLimits(a,b); }
    int GetNumBranchLodLevels() const { return tree_->GetNumBranchLodLevels(); }
    int GetNumFrondLodLevels() const { return tree_->GetNumFrondLodLevels(); }
    int GetNumLeafLodLevels() const { return tree_->GetNumLeafLodLevels(); }
    const float* GetLeafBillboardTable(unsigned int& n) const { return tree_->GetLeafBillboardTable(n); }
    void DeleteTransientData() { tree_->DeleteTransientData(); }
    float SetWindStrength(float s) { return tree_->SetWindStrength(s); }
    void ComputeWindEffects(bool b,bool l,bool f=true) { tree_->ComputeWindEffects(b,l,f); }
    unsigned int GetCollisionObjectCount() const { return static_cast<unsigned int>((std::max)(0,tree_->GetNumCollisionObjects())); }
    void GetCollisionObject(unsigned int i, ECollisionObjectType& t, float* p,float* d,float* e=nullptr)
    { tree_->GetCollisionObject(i,t,p,d,e); }
    static void SetNumWindMatrices(int n) { Native::SetNumWindMatrices(n); }
    static void SetWindMatrix(unsigned int n,const float* m) { Native::SetWindMatrix(n,m); }
    static void SetTime(float t) { Native::SetTime(t); }
    static void SetTextureFlip(bool x) { Native::SetTextureFlip(x); }
    static void SetDropToBillboard(bool x) { Native::SetDropToBillboard(x); }
    static void SetCamera(const float* p,const float* d) { Native::SetCamera(p,d); }
    static void SetLightState(unsigned int i,bool b) { Native::SetLightState(i,b); }
    static void SetLightAttributes(unsigned int i,const float* p) { Native::SetLightAttributes(i,p); }
};

// Only the opt-in legacy overlay includes this header. Native SDK tools use the
// unmodified public header and never see this source-compatibility alias.
#define CSpeedTreeRT AmphyLegacySpeedTreeRT
