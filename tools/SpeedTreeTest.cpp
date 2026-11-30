#include <SpeedTreeRT.h>
#include "LibSpline_Source/IdvSpline.h"
#include <windows.h>
#include <crtdbg.h>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <limits>
#include <vector>
#include <cstring>
#include <cstdlib>

static int splineTest()
{
    stBezierSpline spline;
    // Uninitialized curves must never read an uninitialized LUT.
    if (!std::isfinite(spline.EvaluateWithoutVariance(0.5f))) return 10;
    const float values[] = {-1.0f,0.0f,0.5f,1.0f,2.0f,
        std::numeric_limits<float>::quiet_NaN(),
        std::numeric_limits<float>::infinity(),
        -std::numeric_limits<float>::infinity()};
    stBezierSpline curve(st_string("BezierSpline 0 1 0 { 2 0 0 1 0 0 1 1 1 0 0 }"));
    stBezierSpline constant(st_string("BezierSpline 0 1 0 { 1 0 0.25 1 0 0 }"));
    stBezierSpline zeroWidth(st_string("BezierSpline 0 1 0 { 2 0.5 0.1 1 0 0 0.5 0.9 1 0 0 }"));
    if (std::fabs(constant.EvaluateWithoutVariance(0.7f)-0.25f)>0.001f ||
        !std::isfinite(zeroWidth.EvaluateWithoutVariance(0.5f))) return 14;
    const float start = curve.EvaluateWithoutVariance(0);
    const float end = curve.EvaluateWithoutVariance(1);
    for (float v : values)
        if (!std::isfinite(curve.Evaluate(v)) ||
            !std::isfinite(curve.EvaluateWithoutVariance(v)) ||
            !std::isfinite(curve.ScaledVariance(v))) return 11;
    if (std::fabs(start) > 0.001f || std::fabs(end - 1.0f) > 0.001f) return 12;
    if (curve.EvaluateWithoutVariance(values[5]) != start ||
        curve.EvaluateWithoutVariance(values[6]) != end) return 13;
    std::puts("SPLINE PASS");
    return 0;
}
int main(int argc, char** argv)
{
    SetErrorMode(SEM_NOGPFAULTERRORBOX);
#ifdef _DEBUG
    _CrtSetReportMode(_CRT_ASSERT, _CRTDBG_MODE_FILE);
    _CrtSetReportFile(_CRT_ASSERT, _CRTDBG_FILE_STDERR);
#endif
    static_assert(sizeof(void*) == 8);
    if (argc == 2 && std::strcmp(argv[1],"--spline") == 0) return splineTest();
    if (argc < 2 || argc > 3) return 1;
    unsigned long seed = argc == 3 ? std::strtoul(argv[2],nullptr,10) : 1;
    std::ifstream file(argv[1], std::ios::binary);
    if (!file) return 2;
    std::vector<unsigned char> data((std::istreambuf_iterator<char>(file)), {});
    if (data.empty() || data.size() > (std::numeric_limits<unsigned int>::max)()) return 3;
    CSpeedTreeRT::SetNumWindMatrices(40);
    CSpeedTreeRT::SetTextureFlip(true);
    CSpeedTreeRT tree;
    if (!tree.LoadTree(data.data(),static_cast<unsigned int>(data.size()))) {
        std::printf("LOAD FAILED: %s\n",CSpeedTreeRT::GetCurrentError()); return 4;
    }
    tree.SetBranchLightingMethod(CSpeedTreeRT::LIGHT_STATIC);
    tree.SetLeafLightingMethod(CSpeedTreeRT::LIGHT_STATIC);
    tree.SetFrondLightingMethod(CSpeedTreeRT::LIGHT_STATIC);
    tree.SetBranchWindMethod(CSpeedTreeRT::WIND_NONE);
    tree.SetLeafWindMethod(CSpeedTreeRT::WIND_NONE);
    tree.SetFrondWindMethod(CSpeedTreeRT::WIND_NONE);
    tree.SetNumLeafRockingGroups(1);
    if (!tree.Compute(nullptr,static_cast<unsigned int>(seed))) {
        std::printf("COMPUTE FAILED: %s\n",CSpeedTreeRT::GetCurrentError()); return 5;
    }
    float bounds[6]{};
    tree.GetBoundingBox(bounds);
    for (float x : bounds) if (!std::isfinite(x)) return 6;
    for (int i=0;i<3;++i) if (bounds[i]>bounds[i+3]) return 6;
    tree.SetLodLevel(1.0f);
    CSpeedTreeRT::SGeometry geometry;
    tree.GetGeometry(geometry,SpeedTree_BranchGeometry|SpeedTree_FrondGeometry|SpeedTree_LeafGeometry);
    for (const auto* indexed : {&geometry.m_sBranches,&geometry.m_sFronds}) {
        const char* part = indexed == &geometry.m_sBranches ? "BRANCHES" : "FRONDS";
        std::printf("%s: vertices=%d lods=%d\n", part, indexed->m_nNumVertices, indexed->m_nNumLods);
        if (indexed->m_nNumVertices < 0 || indexed->m_nNumLods < 0) { std::puts("INVALID GEOMETRY COUNT"); return 7; }
        if (indexed->m_nNumVertices && !indexed->m_pCoords) { std::puts("MISSING COORDINATES"); return 7; }
        for (int v=0;v<indexed->m_nNumVertices;++v)
            for(int j=0;j<3;++j) if (!std::isfinite(indexed->m_pCoords[3ull*v+j])) { std::printf("NON-FINITE VERTEX: %s index=%d axis=%d value=%g\n", part,v,j,indexed->m_pCoords[3ull*v+j]); return 7; }
        if (!indexed->m_nNumVertices) continue;
        if (indexed->m_nNumLods && (!indexed->m_pNumStrips || !indexed->m_pStripLengths || !indexed->m_pStrips)) return 8;
        for (int lod=0;lod<indexed->m_nNumLods;++lod)
            for (int strip=0;strip<indexed->m_pNumStrips[lod];++strip)
                for (int i=0;i<indexed->m_pStripLengths[lod][strip];++i) {
                    const int index=indexed->m_pStrips[lod][strip][i];
                    if (index<0 || index>=indexed->m_nNumVertices) return 8;
                }
    }
    if (geometry.m_nNumLeafLods<0 || (geometry.m_nNumLeafLods && !geometry.m_pLeaves)) return 9;
    for(int lod=0;lod<geometry.m_nNumLeafLods;++lod) {
        const auto& leaves=geometry.m_pLeaves[lod];
        if(leaves.m_nNumLeaves<0 || (leaves.m_nNumLeaves && !leaves.m_pCenterCoords)) return 9;
        for(int i=0;i<leaves.m_nNumLeaves;++i)
            for(int j=0;j<3;++j) if(!std::isfinite(leaves.m_pCenterCoords[3ull*i+j])) return 9;
    }
    std::printf("COMPUTE OK seed=%lu branches=%d fronds=%d leafLods=%d bounds=%g,%g,%g,%g,%g,%g\n",seed,
        geometry.m_sBranches.m_nNumVertices,geometry.m_sFronds.m_nNumVertices,geometry.m_nNumLeafLods,
        bounds[0],bounds[1],bounds[2],bounds[3],bounds[4],bounds[5]);
    return 0;
}
