// In a recompiled module only (one generated file includes it): the Mips3 member functions the handlers of mips3_ops.h
// call that are not inline. The module has no copy of mips3.cpp; these call the program's own functions through the table
// the program hands over (mips3_recomp_registry.h), so an exception, a COP0 write or a device access in a recompiled block
// runs the very code the interpreter runs.
#pragma once

#include "mips3.h"
#include "mips3_recomp_registry.h"

extern const Mips3RcHost *mips3_rc_host;   // (cruisn_rc_module.cpp; set by the program when it attaches the module)

namespace mips {
void Mips3::generate_exception(int exception, uint32_t ipc) { mips3_rc_host->generate_exception(*this, exception, ipc); }
void Mips3::generate_tlb_exception(int exception, uint32_t address, uint32_t ipc) { mips3_rc_host->generate_tlb_exception(*this, exception, address, ipc); }
void Mips3::address_error(int exception, uint32_t address, uint32_t ipc) { mips3_rc_host->address_error(*this, exception, address, ipc); }
uint64_t Mips3::get_cop0_reg(int idx) { return mips3_rc_host->get_cop0_reg(*this, idx); }
bool Mips3::set_cop0_reg(int idx, uint64_t val, uint32_t ipc) { return mips3_rc_host->set_cop0_reg(*this, idx, val, ipc); }
uint32_t Mips3::get_cop1_creg(int idx) { return mips3_rc_host->get_cop1_creg(*this, idx); }
void Mips3::set_cop1_creg(int idx, uint32_t val) { mips3_rc_host->set_cop1_creg(*this, idx, val); }
void Mips3::tlbr() { mips3_rc_host->tlbr(*this); }
void Mips3::tlbwi() { mips3_rc_host->tlbwi(*this); }
void Mips3::tlbwr() { mips3_rc_host->tlbwr(*this); }
void Mips3::tlbp() { mips3_rc_host->tlbp(*this); }
void Mips3::update_sr() { mips3_rc_host->update_sr(*this); }
uint32_t Mips3::read32_slow(uint32_t pa, uint32_t mask) { return mips3_rc_host->read32_slow(*this, pa, mask); }
void Mips3::write32_slow(uint32_t pa, uint32_t data, uint32_t mask) { mips3_rc_host->write32_slow(*this, pa, data, mask); }
} // namespace mips
