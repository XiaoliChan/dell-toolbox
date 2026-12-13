#include "hal/win/DpmServiceClient.h"

#include "core/Logger.h"

#include <windows.h>
#include <objbase.h>

namespace dtb::win {
namespace {

constexpr wchar_t kProgId[] = L"Dell.CommandPowerManager.Service.ComponentService";

IDispatch* dispatchFromProgId(const wchar_t* progId) {
    CLSID clsid = {};
    if (FAILED(CLSIDFromProgID(progId, &clsid)))
        return nullptr;
    IDispatch* dispatch = nullptr;
    if (FAILED(CoCreateInstance(clsid, nullptr, CLSCTX_LOCAL_SERVER, IID_IDispatch,
                                reinterpret_cast<void**>(&dispatch))))
        return nullptr;
    return dispatch;
}

bool isFatalRejection(HRESULT hr) {
    return hr == E_ACCESSDENIED || hr == CO_E_SERVER_EXEC_FAILURE
           || HRESULT_FACILITY(hr) == FACILITY_RPC;
}
} // namespace

DpmServiceClient::~DpmServiceClient() {
    if (m_dispatch)
        static_cast<IDispatch*>(m_dispatch)->Release();
}

void DpmServiceClient::initialize() {
    if (m_dispatch)
        return;
    IDispatch* dispatch = dispatchFromProgId(kProgId);
    if (!dispatch) {
        dtbLog(info) << "DPM ComponentService not present";
        return;
    }
    wchar_t* names[1] = {const_cast<wchar_t*>(L"ExecuteDACommand")};
    DISPID dispid = DISPID_UNKNOWN;
    if (FAILED(dispatch->GetIDsOfNames(IID_NULL, names, 1, LOCALE_USER_DEFAULT, &dispid))) {
        dispatch->Release();
        dtbLog(info) << "DPM ComponentService: ExecuteDACommand not found";
        return;
    }
    m_dispatch = dispatch;
    m_dispid = dispid;
    dtbLog(info) << "DPM ComponentService channel ready";
}

bool DpmServiceClient::execute(std::vector<unsigned char>& buffer) {
    auto* dispatch = static_cast<IDispatch*>(m_dispatch);
    if (!dispatch)
        return false;

    SAFEARRAYBOUND bound{static_cast<ULONG>(buffer.size()), 0};
    SAFEARRAY* psa = SafeArrayCreate(VT_UI1, 1, &bound);
    if (!psa)
        return false;
    memcpy(psa->pvData, buffer.data(), buffer.size());

    // byref so the service's response lands back in our array. For VT_BYREF
    // the VARIANT must hold a POINTER TO the safearray pointer, not the
    // safearray itself - getting this wrong crashes the marshaler.
    VARIANT arg;
    VariantInit(&arg);
    arg.vt = VT_BYREF | VT_ARRAY | VT_UI1;
    arg.pparray = &psa;

    DISPPARAMS params = {&arg, nullptr, 1, 0};
    EXCEPINFO excep = {};
    VARIANT result;
    VariantInit(&result);
    HRESULT hr = dispatch->Invoke(m_dispid, IID_NULL, LOCALE_USER_DEFAULT, DISPATCH_METHOD, &params,
                                  &result, &excep, nullptr);
    if (hr == DISP_E_EXCEPTION && excep.bstrDescription) {
        dtbLog(debug) << "ExecuteDACommand exception:"
                      << QString::fromWCharArray(excep.bstrDescription);
    }
    SysFreeString(excep.bstrDescription);
    SysFreeString(excep.bstrSource);
    SysFreeString(excep.bstrHelpFile);
    VariantClear(&result);
    if (FAILED(hr)) {
        SafeArrayDestroy(psa);
        // Only abort remaining size probes on permission/RPC rejections;
        // DISP_E_EXCEPTION / E_INVALIDARG can be a size-specific mismatch.
        if (isFatalRejection(hr))
            m_rejecting = true;
        if (!m_warnedInvoke) {
            dtbLog(warn) << "ExecuteDACommand invoke failed 0x" << Qt::hex << hr
                         << (m_rejecting ? "- DPM service rejects DA calls, falling back to BFn WMI"
                                         : "- retrying remaining buffer sizes");
            m_warnedInvoke = true;
        }
        return false;
    }
    LONG lower = 0, upper = -1;
    if (!psa || SafeArrayGetDim(psa) != 1 || SafeArrayGetElemsize(psa) != 1
        || FAILED(SafeArrayGetLBound(psa, 1, &lower))
        || FAILED(SafeArrayGetUBound(psa, 1, &upper))
        || static_cast<long long>(upper) - lower + 1 < static_cast<long long>(buffer.size())) {
        if (psa)
            SafeArrayDestroy(psa);
        return false;
    }
    void* data = nullptr;
    const bool accessed = SUCCEEDED(SafeArrayAccessData(psa, &data));
    if (accessed) {
        memcpy(buffer.data(), data, buffer.size());
        SafeArrayUnaccessData(psa);
    }
    SafeArrayDestroy(psa);
    return accessed;
}

} // namespace dtb::win
