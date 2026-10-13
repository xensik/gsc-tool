// Copyright 2026 xensik. All rights reserved.
//
// Use of this source code is governed by a GNU GPLv3 license
// that can be found in the LICENSE file.

#include "xsk/stdinc.hpp"
#include "xsk/gsc/isa/arc/layout.hpp"

namespace xsk::gsc::arc
{

namespace
{

constexpr auto make_layouts() -> layout_table
{
    auto table = layout_table{};

    auto const set = [&table](opcode op, enc first = enc::none, enc second = enc::none) {
        table[static_cast<usize>(op)].parts = { first, second };
    };

    set(opcode::end);
    set(opcode::ret);
    set(opcode::get_undefined);
    set(opcode::get_zero);
    set(opcode::get_level_object);
    set(opcode::get_anim_object);
    set(opcode::get_self);
    set(opcode::get_level);
    set(opcode::get_game);
    set(opcode::get_anim);
    set(opcode::get_game_ref);
    set(opcode::create_local_variable);
    set(opcode::eval_array);
    set(opcode::eval_array_ref);
    set(opcode::clear_array);
    set(opcode::empty_array);
    set(opcode::get_self_object);
    set(opcode::safe_set_variable_field_cached);
    set(opcode::clear_params);
    set(opcode::check_clear_params);
    set(opcode::set_variable_field);
    set(opcode::wait);
    set(opcode::waittill_frame_end);
    set(opcode::pre_script_call);
    set(opcode::dec_top);
    set(opcode::cast_field_object);
    set(opcode::cast_bool);
    set(opcode::bool_not);
    set(opcode::bool_complement);
    set(opcode::inc);
    set(opcode::dec);
    set(opcode::bit_or);
    set(opcode::bit_xor);
    set(opcode::bit_and);
    set(opcode::equal);
    set(opcode::not_equal);
    set(opcode::less);
    set(opcode::greater);
    set(opcode::less_equal);
    set(opcode::greater_equal);
    set(opcode::shift_left);
    set(opcode::shift_right);
    set(opcode::plus);
    set(opcode::minus);
    set(opcode::multiply);
    set(opcode::divide);
    set(opcode::mod);
    set(opcode::size);
    set(opcode::waittill);
    set(opcode::notify);
    set(opcode::endon);
    set(opcode::void_codepos);
    set(opcode::vector);
    set(opcode::real_wait);
    set(opcode::is_defined);
    set(opcode::vector_scale);
    set(opcode::angles_to_up);
    set(opcode::angles_to_right);
    set(opcode::angles_to_forward);
    set(opcode::angle_clamp180);
    set(opcode::vector_to_angles);
    set(opcode::abs);
    set(opcode::get_time);
    set(opcode::get_dvar);
    set(opcode::get_dvar_int);
    set(opcode::get_dvar_float);
    set(opcode::get_dvar_vector);
    set(opcode::get_dvar_color_red);
    set(opcode::get_dvar_color_green);
    set(opcode::get_dvar_color_blue);
    set(opcode::get_dvar_color_alpha);
    set(opcode::first_array_key);
    set(opcode::next_array_key);
    set(opcode::prof_begin);
    set(opcode::prof_end);
    set(opcode::safe_dec_top);
    set(opcode::nop);
    set(opcode::abort);
    set(opcode::object);
    set(opcode::thread_object);
    set(opcode::eval_local_variable);
    set(opcode::eval_local_variable_ref);
    set(opcode::get_classes_object);
    set(opcode::get_classes);
    set(opcode::get_world_object);
    set(opcode::get_world);
    set(opcode::super_equal);
    set(opcode::super_not_equal);
    set(opcode::get_byte, enc::imm_u8);
    set(opcode::get_neg_byte, enc::imm_u8);
    set(opcode::waittillmatch, enc::imm_u8);
    set(opcode::vector_constant, enc::imm_u8);
    set(opcode::remove_local_variables, enc::imm_u8);
    set(opcode::eval_local_variable_cached, enc::imm_u8);
    set(opcode::eval_local_array_ref_cached, enc::imm_u8);
    set(opcode::safe_set_waittill_variable_field_cached, enc::imm_u8);
    set(opcode::eval_local_variable_ref_cached, enc::imm_u8);
    set(opcode::script_function_call_pointer, enc::imm_u8);
    set(opcode::script_method_call_pointer, enc::imm_u8);
    set(opcode::script_thread_call_pointer, enc::imm_u8);
    set(opcode::script_method_thread_call_pointer, enc::imm_u8);
    set(opcode::get_unsigned_short, enc::imm_u16);
    set(opcode::get_neg_unsigned_short, enc::imm_u16);
    set(opcode::get_integer, enc::int_or_tree);
    set(opcode::get_float, enc::imm_f32);
    set(opcode::get_uintptr, enc::hash64);
    set(opcode::get_api_function, enc::hash64);
    set(opcode::get_vector, enc::vec3);
    set(opcode::get_string, enc::string);
    set(opcode::get_istring, enc::string);
    set(opcode::get_animation, enc::anim);
    set(opcode::get_hash, enc::hashed);
    set(opcode::script_function_call_class, enc::class_call);
    set(opcode::script_thread_call_class, enc::class_call);
    set(opcode::safe_create_local_variables, enc::params);
    set(opcode::eval_field_variable, enc::field);
    set(opcode::eval_field_variable_ref, enc::field);
    set(opcode::clear_field_variable, enc::field);
    set(opcode::eval_local_variable_cached_debug, enc::field);
    set(opcode::eval_local_variable_ref_cached_debug, enc::field);
    set(opcode::eval_level_field_variable_ref, enc::field);
    set(opcode::eval_level_field_variable, enc::field);
    set(opcode::eval_self_field_variable_ref, enc::field);
    set(opcode::eval_self_field_variable, enc::field);
    set(opcode::new_object, enc::field);
    set(opcode::get_function, enc::import);
    set(opcode::call_builtin, enc::skip, enc::import);
    set(opcode::call_builtin_method, enc::skip, enc::import);
    set(opcode::script_function_call, enc::skip, enc::import);
    set(opcode::script_method_call, enc::skip, enc::import);
    set(opcode::script_thread_call, enc::skip, enc::import);
    set(opcode::script_method_thread_call, enc::skip, enc::import);
    set(opcode::jump_on_false, enc::jump16);
    set(opcode::jump_on_true, enc::jump16);
    set(opcode::jump_on_false_expr, enc::jump16);
    set(opcode::jump_on_true_expr, enc::jump16);
    set(opcode::jump, enc::jump16);
    set(opcode::jump_back, enc::jump16);
    set(opcode::devblock_begin, enc::jump16);
    set(opcode::begin_switch, enc::begin_switch);
    set(opcode::end_switch, enc::switch_table);

    return table;
}

} // namespace

// an opcode with no row here is one the instruction set has no layout for
extern constexpr layout_table layouts = make_layouts();

} // namespace xsk::gsc::arc
