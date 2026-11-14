#ifndef TI99SIM_ENDIAN_COMPAT_H_
#define TI99SIM_ENDIAN_COMPAT_H_

#if defined( __APPLE__ )
	#include <machine/endian.h>

	#ifdef __BIG_ENDIAN
		#undef __BIG_ENDIAN
	#endif
	#ifdef __LITTLE_ENDIAN
		#undef __LITTLE_ENDIAN
	#endif
	#ifdef __BYTE_ORDER
		#undef __BYTE_ORDER
	#endif

	#define __BIG_ENDIAN 4321
	#define __LITTLE_ENDIAN 1234
	#if defined( __BYTE_ORDER__ ) && defined( __ORDER_BIG_ENDIAN__ ) && ( __BYTE_ORDER__ == __ORDER_BIG_ENDIAN__ )
		#define __BYTE_ORDER __BIG_ENDIAN
	#else
		#define __BYTE_ORDER __LITTLE_ENDIAN
	#endif
#else
	#include_next <endian.h>
#endif

#endif
