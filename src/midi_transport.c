/*
 * picoruby-midi_transport - VM selection wrapper
 *
 * The gem is C for other gems' C: it defines no Ruby class, only the
 * initializers the build expects.
 */

#if defined(PICORB_VM_MRUBY)
  #include "mruby/midi_transport.c"
#elif defined(PICORB_VM_MRUBYC)
  #include "mrubyc/midi_transport.c"
#endif
