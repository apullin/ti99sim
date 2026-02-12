#ifndef TI99SIM_ENDIAN_COMPAT_H_
#define TI99SIM_ENDIAN_COMPAT_H_

#if defined( __APPLE__ )
	#include <machine/endian.h>

	#ifndef __BIG_ENDIAN
		#ifdef BIG_ENDIAN
			#define __BIG_ENDIAN BIG_ENDIAN
		#endif
	#endif

	#ifndef __LITTLE_ENDIAN
		#ifdef LITTLE_ENDIAN
			#define __LITTLE_ENDIAN LITTLE_ENDIAN
		#endif
	#endif

	#ifndef __BYTE_ORDER
		#ifdef BYTE_ORDER
			#define __BYTE_ORDER BYTE_ORDER
		#endif
	#endif
#else
	#include_next <endian.h>
#endif

#endif
