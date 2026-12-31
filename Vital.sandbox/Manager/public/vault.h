/*----------------------------------------------------------------
     Resource: Vital.sandbox
     Script: Manager: vault.h
     Author: ov-studio
     Developer(s): Aviril, Tron, Mario, Аниса, A-Variakojiene
     DOC: 25/12/2026
     Desc: Vault Manager
----------------------------------------------------------------*/


//////////////
// Imports //
//////////////

#pragma once
#include <Vital.sandbox/Vital/tool.h>


////////////////////////////
// Vital: Manager: Vault //
////////////////////////////

#if defined(VSDK_Client)
namespace Vital::Manager::Vault {
    void install(const std::string& id);
}
#endif
