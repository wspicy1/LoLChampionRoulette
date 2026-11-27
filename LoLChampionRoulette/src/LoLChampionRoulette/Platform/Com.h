// Com.h - minimal COM helpers: a ComPtr and a lambda-backed WebView2 callback handler.
//
// Implemented by hand (instead of WRL) so the same sources build with MSVC and, for CI, MinGW.
#pragma once

#include "WebView2Include.h"

#include <atomic>
#include <functional>
#include <utility>

namespace lol::win {

template <class T> class ComPtr {
public:
    ComPtr() = default;
    ComPtr(std::nullptr_t) {}
    ComPtr(T* p) : p_(p) { if (p_) p_->AddRef(); }
    ComPtr(const ComPtr& o) : p_(o.p_) { if (p_) p_->AddRef(); }
    ComPtr(ComPtr&& o) noexcept : p_(std::exchange(o.p_, nullptr)) {}
    ~ComPtr() { Reset(); }
    ComPtr& operator=(const ComPtr& o) { if (this != &o) { Reset(); p_ = o.p_; if (p_) p_->AddRef(); } return *this; }
    ComPtr& operator=(ComPtr&& o) noexcept { if (this != &o) { Reset(); p_ = std::exchange(o.p_, nullptr); } return *this; }

    void Reset() { if (p_) { p_->Release(); p_ = nullptr; } }
    T* Get() const { return p_; }
    T** Put() { Reset(); return &p_; }          // for out-parameters
    T* operator->() const { return p_; }
    explicit operator bool() const { return p_ != nullptr; }

    // QueryInterface into another ComPtr; returns an empty pointer if unsupported.
    template <class U> ComPtr<U> As() const {
        ComPtr<U> out;
        if (p_) p_->QueryInterface(__uuidof(U), reinterpret_cast<void**>(out.Put()));
        return out;
    }
    // Takes ownership of a pointer that already carries a reference.
    static ComPtr Attach(T* p) { ComPtr c; c.p_ = p; return c; }

private:
    T* p_ = nullptr;
};

namespace detail {
template <class M> struct InvokeTraits;
template <class I, class... A> struct InvokeTraits<HRESULT (STDMETHODCALLTYPE I::*)(A...)> {
    using Fn = std::function<HRESULT(A...)>;
    template <class Base> struct Impl : Base {
        Fn fn;
        explicit Impl(Fn f) : fn(std::move(f)) {}
        HRESULT STDMETHODCALLTYPE Invoke(A... a) override { return fn ? fn(a...) : S_OK; }
    };
};

template <class I> class Handler final : public InvokeTraits<decltype(&I::Invoke)>::template Impl<I> {
    using Base = typename InvokeTraits<decltype(&I::Invoke)>::template Impl<I>;
    std::atomic<ULONG> refs_{1};

public:
    using Base::Base;
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppv) override {
        if (!ppv) return E_POINTER;
        if (IsEqualIID(riid, __uuidof(IUnknown)) || IsEqualIID(riid, __uuidof(I))) {
            *ppv = static_cast<I*>(this);
            AddRef();
            return S_OK;
        }
        *ppv = nullptr;
        return E_NOINTERFACE;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return ++refs_; }
    ULONG STDMETHODCALLTYPE Release() override {
        const ULONG r = --refs_;
        if (r == 0) delete this;
        return r;
    }
};
} // namespace detail

// Wraps a lambda in a COM object implementing the WebView2 handler interface I.
template <class I, class F> ComPtr<I> Callback(F&& f) {
    return ComPtr<I>::Attach(new detail::Handler<I>(std::forward<F>(f)));
}

} // namespace lol::win
