#ifndef Y35A_BATT_VERIFIED_INPUTS_GATE_V144_H
#define Y35A_BATT_VERIFIED_INPUTS_GATE_V144_H
/* Experimental producers, SMB358 decoupling and OCV use are default OFF.
 * R9 verification is unconditional, including with this switch at zero.
 * This switch cannot replace field verification or hardware calibration. */
#ifndef Y35A_BATT_V144_VERIFIED_INPUTS_ENABLE
#define Y35A_BATT_V144_VERIFIED_INPUTS_ENABLE 0
#endif
#if Y35A_BATT_V144_VERIFIED_INPUTS_ENABLE != 0 && Y35A_BATT_V144_VERIFIED_INPUTS_ENABLE != 1
#error "Y35A_BATT_V144_VERIFIED_INPUTS_ENABLE must be 0 or 1"
#endif
#endif
