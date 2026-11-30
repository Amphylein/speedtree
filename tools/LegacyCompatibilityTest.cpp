#include <SpeedTreeRT.h>
#include <windows.h>
#include <crtdbg.h>
#include <cstdio>
#include <cstdlib>
#include <cmath>
#include <memory>
int main(int argc,char** argv)
{
    SetErrorMode(SEM_NOGPFAULTERRORBOX);
#ifdef _DEBUG
    _CrtSetReportMode(_CRT_ASSERT,_CRTDBG_MODE_FILE);
    _CrtSetReportFile(_CRT_ASSERT,_CRTDBG_FILE_STDERR);
#endif
    if(argc<2 || argc>3) return 1;
    CSpeedTreeRT::SetNumWindMatrices(40);
    CSpeedTreeRT::SetTextureFlip(true);
    CSpeedTreeRT tree;
    if(!tree.LoadTree(argv[1])) { std::printf("LOAD FAILED: %s\n",tree.GetCurrentError()); return 2; }
    tree.SetBranchLightingMethod(CSpeedTreeRT::LIGHT_STATIC);
    tree.SetLeafLightingMethod(CSpeedTreeRT::LIGHT_STATIC);
    tree.SetFrondLightingMethod(CSpeedTreeRT::LIGHT_STATIC);
    tree.SetBranchWindMethod(CSpeedTreeRT::WIND_NONE);
    tree.SetLeafWindMethod(CSpeedTreeRT::WIND_NONE);
    tree.SetFrondWindMethod(CSpeedTreeRT::WIND_NONE);
    tree.SetNumLeafRockingGroups(1);
    const auto seed=argc==3?static_cast<unsigned int>(std::strtoul(argv[2],nullptr,10)):1u;
    if(!tree.Compute(nullptr,seed)) { std::printf("COMPAT FAILED: %s\n",tree.GetCurrentError()); return 3; }
    try {
        CSpeedTreeRT::STextures textures;
        tree.GetTextures(textures);
        CSpeedTreeRT::SGeometry g;
        const float eye[3]={0,-1000,100};
        const float direction[3]={0,1,0};
        CSpeedTreeRT::SetCamera(eye,direction);
        tree.SetLodLevel(1.0f);
        tree.GetGeometry(g);
        for(int i=0;i<tree.GetNumBranchLodLevels();++i) tree.GetGeometry(g,SpeedTree_BranchGeometry,i);
        for(int i=0;i<tree.GetNumFrondLodLevels();++i) tree.GetGeometry(g,SpeedTree_FrondGeometry,-1,i);
        for(int i=0;i<tree.GetNumLeafLodLevels();++i) tree.GetGeometry(g,SpeedTree_LeafGeometry,-1,-1,i);
        std::unique_ptr<CSpeedTreeRT> instance(tree.MakeInstance());
        if(!instance) return 4;
        instance->SetTreePosition(100,200,300);
        instance->SetLodLevel(1.0f);
        instance->GetGeometry(g);
        for(unsigned int i=0;i<tree.GetCollisionObjectCount();++i) {
            CSpeedTreeRT::ECollisionObjectType type;
            float p[3]{},d[3]{},angles[3]{};
            tree.GetCollisionObject(i,type,p,d,angles);
            for(float x:p) if(!std::isfinite(x)) return 5;
        }
        std::printf("LEGACY GEOMETRY PASS seed=%u\n",seed);
    } catch(const std::exception& e) { std::printf("COMPAT FAILED: %s\n",e.what()); return 6; }
    return 0;
}
