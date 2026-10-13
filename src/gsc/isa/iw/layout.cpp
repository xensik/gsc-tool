// Copyright 2026 xensik. All rights reserved.
//
// Use of this source code is governed by a GNU GPLv3 license
// that can be found in the LICENSE file.

#include "xsk/stdinc.hpp"
#include "xsk/gsc/isa/iw/layout.hpp"

namespace xsk::gsc::iw
{

namespace
{

constexpr auto make_layouts() -> layout_table
{
    auto table = layout_table{};

    auto const set = [&table](opcode op, enc first = enc::none, enc second = enc::none) {
        table[static_cast<usize>(op)].parts = { first, second };
    };

    set(opcode::cast_field_object);
    set(opcode::plus);
    set(opcode::get_game_ref);
    set(opcode::get_thisthread);
    set(opcode::greater);
    set(opcode::shift_right);
    set(opcode::dec);
    set(opcode::bit_or);
    set(opcode::equal);
    set(opcode::clear_local_variable_field_cached0);
    set(opcode::notify);
    set(opcode::pre_script_call);
    set(opcode::get_undefined);
    set(opcode::set_local_variable_field_cached0);
    set(opcode::get_level);
    set(opcode::size);
    set(opcode::add_array);
    set(opcode::endon);
    set(opcode::shift_left);
    set(opcode::eval_local_array_ref_cached0);
    set(opcode::ret);
    set(opcode::safe_set_variable_field_cached0);
    set(opcode::get_self_object);
    set(opcode::get_game);
    set(opcode::eval_array);
    set(opcode::get_self);
    set(opcode::end);
    set(opcode::less_equal);
    set(opcode::eval_local_variable_cached0);
    set(opcode::eval_local_variable_cached1);
    set(opcode::eval_local_variable_cached2);
    set(opcode::eval_local_variable_cached3);
    set(opcode::eval_local_variable_cached4);
    set(opcode::eval_local_variable_cached5);
    set(opcode::script_method_call_pointer);
    set(opcode::check_clear_params);
    set(opcode::waittillmatch2);
    set(opcode::minus);
    set(opcode::greater_equal);
    set(opcode::vector);
    set(opcode::clear_array);
    set(opcode::dec_top);
    set(opcode::cast_bool);
    set(opcode::eval_array_ref);
    set(opcode::get_zero);
    set(opcode::wait);
    set(opcode::waittill);
    set(opcode::get_anim_object);
    set(opcode::mod);
    set(opcode::clear_params);
    set(opcode::script_function_call_pointer);
    set(opcode::empty_array);
    set(opcode::clear_variable_field);
    set(opcode::eval_new_local_variable_ref_cached0);
    set(opcode::bool_complement);
    set(opcode::less);
    set(opcode::bool_not);
    set(opcode::waittill_frame_end);
    set(opcode::waitframe);
    set(opcode::get_level_object);
    set(opcode::inc);
    set(opcode::get_anim);
    set(opcode::set_variable_field);
    set(opcode::divide);
    set(opcode::multiply);
    set(opcode::eval_local_variable_ref_cached0);
    set(opcode::bit_and);
    set(opcode::void_codepos);
    set(opcode::not_equal);
    set(opcode::bit_xor);
    set(opcode::bool_not_after_and);
    set(opcode::is_defined);
    set(opcode::is_true);
    set(opcode::get_byte, enc::imm_u8);
    set(opcode::get_neg_byte, enc::imm_u8);
    set(opcode::get_unsigned_short, enc::imm_u16);
    set(opcode::get_neg_unsigned_short, enc::imm_u16);
    set(opcode::get_unsigned_int, enc::imm_u32);
    set(opcode::get_neg_unsigned_int, enc::imm_u32);
    set(opcode::get_integer, enc::imm_i32);
    set(opcode::get_integer64, enc::imm_i64);
    set(opcode::get_float, enc::imm_f32);
    set(opcode::get_vector, enc::vec3);
    set(opcode::get_string, enc::string);
    set(opcode::get_istring, enc::string);
    set(opcode::get_animation, enc::anim);
    set(opcode::get_anim_tree, enc::animtree);
    set(opcode::get_unkx_hash, enc::hash32);
    set(opcode::get_stat_hash, enc::hash64);
    set(opcode::get_enum_hash, enc::hash64);
    set(opcode::get_dvar_hash, enc::hash64);
    set(opcode::waittillmatch, enc::imm_u8);
    set(opcode::clear_local_variable_field_cached, enc::imm_u8);
    set(opcode::set_local_variable_field_cached, enc::imm_u8);
    set(opcode::remove_local_variables, enc::imm_u8);
    set(opcode::eval_local_variable_ref_cached, enc::imm_u8);
    set(opcode::eval_local_array_ref_cached, enc::imm_u8);
    set(opcode::safe_set_variable_field_cached, enc::imm_u8);
    set(opcode::eval_local_variable_cached, enc::imm_u8);
    set(opcode::safe_set_waittill_variable_field_cached, enc::imm_u8);
    set(opcode::eval_local_variable_object_cached, enc::imm_u8);
    set(opcode::eval_local_array_cached, enc::imm_u8);
    set(opcode::create_local_variable, enc::local);
    set(opcode::eval_new_local_array_ref_cached0, enc::local);
    set(opcode::safe_create_variable_field_cached, enc::local);
    set(opcode::set_new_local_variable_field_cached0, enc::local);
    set(opcode::eval_self_field_variable, enc::field);
    set(opcode::set_level_field_variable_field, enc::field);
    set(opcode::clear_field_variable, enc::field);
    set(opcode::eval_field_variable, enc::field);
    set(opcode::eval_field_variable_ref, enc::field);
    set(opcode::eval_level_field_variable, enc::field);
    set(opcode::set_anim_field_variable_field, enc::field);
    set(opcode::set_self_field_variable_field, enc::field);
    set(opcode::eval_anim_field_variable_ref, enc::field);
    set(opcode::eval_level_field_variable_ref, enc::field);
    set(opcode::eval_anim_field_variable, enc::field);
    set(opcode::eval_self_field_variable_ref, enc::field);
    set(opcode::call_builtin_pointer, enc::imm_u8);
    set(opcode::call_builtin_method_pointer, enc::imm_u8);
    set(opcode::script_thread_call_pointer, enc::imm_u8);
    set(opcode::script_child_thread_call_pointer, enc::imm_u8);
    set(opcode::script_method_thread_call_pointer, enc::imm_u8);
    set(opcode::script_method_child_thread_call_pointer, enc::imm_u8);
    set(opcode::get_local_function, enc::call_local);
    set(opcode::script_local_function_call2, enc::call_local);
    set(opcode::script_local_function_call, enc::call_local);
    set(opcode::script_local_method_call, enc::call_local);
    set(opcode::script_local_thread_call, enc::call_local, enc::imm_u8);
    set(opcode::script_local_child_thread_call, enc::call_local, enc::imm_u8);
    set(opcode::script_local_method_thread_call, enc::call_local, enc::imm_u8);
    set(opcode::script_local_method_child_thread_call, enc::call_local, enc::imm_u8);
    set(opcode::get_far_function, enc::call_far);
    set(opcode::script_far_function_call2, enc::call_far);
    set(opcode::script_far_function_call, enc::call_far);
    set(opcode::script_far_method_call, enc::call_far);
    set(opcode::script_far_thread_call, enc::call_far, enc::imm_u8);
    set(opcode::script_far_child_thread_call, enc::call_far, enc::imm_u8);
    set(opcode::script_far_method_thread_call, enc::call_far, enc::imm_u8);
    set(opcode::script_far_method_child_thread_call, enc::call_far, enc::imm_u8);
    set(opcode::call_builtin, enc::func_args);
    set(opcode::call_builtin_method, enc::meth_args);
    set(opcode::get_builtin_function, enc::func);
    set(opcode::call_builtin0, enc::func);
    set(opcode::call_builtin1, enc::func);
    set(opcode::call_builtin2, enc::func);
    set(opcode::call_builtin3, enc::func);
    set(opcode::call_builtin4, enc::func);
    set(opcode::call_builtin5, enc::func);
    set(opcode::get_builtin_method, enc::meth);
    set(opcode::call_builtin_method0, enc::meth);
    set(opcode::call_builtin_method1, enc::meth);
    set(opcode::call_builtin_method2, enc::meth);
    set(opcode::call_builtin_method3, enc::meth);
    set(opcode::call_builtin_method4, enc::meth);
    set(opcode::call_builtin_method5, enc::meth);
    set(opcode::jump_on_false, enc::jump16);
    set(opcode::jump_on_true, enc::jump16);
    set(opcode::jump_on_false_expr, enc::jump16);
    set(opcode::jump_on_true_expr, enc::jump16);
    set(opcode::jump_back, enc::jump_back);
    set(opcode::jump, enc::jump32);
    set(opcode::begin_switch, enc::begin_switch);
    set(opcode::end_switch, enc::switch_table);
    set(opcode::formal_params, enc::params);

    return table;
}

} // namespace

// an opcode with no row here is one the instruction set has no layout for
extern constexpr layout_table layouts = make_layouts();

} // namespace xsk::gsc::iw
