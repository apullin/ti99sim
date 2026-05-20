//----------------------------------------------------------------------------
//
// File:        itest.cpp
// Date:        19-Feb-2026
// Programmer:  Codex
//
// Description: Headless deterministic TI-99/4A integration test runner.
//
//----------------------------------------------------------------------------

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <string>
#include <vector>
#include "common.hpp"
#include "logger.hpp"
#include "cartridge.hpp"
#include "device-support.hpp"
#include "ti994a.hpp"
#include "ti-disk.hpp"
#include "tms9918a.hpp"
#include "itms9901.hpp"
#include "memory.hpp"
#include "option.hpp"
#include "support.hpp"

DBG_REGISTER( __FILE__ );

namespace
{

struct sConfig
{
	std::string cartridgePath { };
	std::string consolePath { };
	std::string typedText { "PRINT \"HELLO\"" };
	std::string expectText { "HELLO" };
	std::string forbidText { };
	std::string waitText { };
	std::string finalContains { };
	std::string finalForbid { };
	char moduleSelect { '2' };
	UINT32 maxSteps { 20000000 };
	UINT32 finalDelaySteps { 0 };
	UINT32 pauseSteps { 2000000 };
	UINT32 waitSteps { 0 };
	bool appendEnter { true };
	bool requirePromptAdvance { false };
	bool verbose { false };
	bool verifyCmdBuffer { true };
	std::string watchPcCsv { };
	std::string watchRange { };
	std::string breakPc { };
	UINT32 breakPcHitTarget { 1 };
	int breakBank { -1 };
	std::string dsk1Path { };
};

struct sKeyCombo
{
	VIRTUAL_KEY_E key1 { VK_NONE };
	VIRTUAL_KEY_E key2 { VK_NONE };
	bool valid { false };
};

class cItestTI994A :
	public cTI994A
{
public:
	using cTI994A::cTI994A;

	bool StepWithTiming( )
	{
		bool ok = cTI994A::Step( );
		TimerHookProc( m_CPU->GetClocks( ));
		return ok;
	}

	iTMS9901 *GetPIC( )
	{
		return m_PIC;
	}

	cTMS9918A *GetVDPImpl( )
	{
		return dynamic_cast<cTMS9918A *>( m_VDP.get( ));
	}

	int GetCpuRegionBank( size_t index ) const
	{
		if(( m_Cartridge == nullptr ) || ( index >= 16 ))
		{
			return -1;
		}
		sMemoryRegion *region = m_Cartridge->GetCpuMemory( index );
		if(( region == nullptr ) || ( region->NumBanks <= 0 ) || ( region->CurBank == nullptr ))
		{
			return -1;
		}
		return static_cast<int>( region->CurBank - &region->Bank[ 0 ] );
	}
};

static bool ParseUInt( const char *text, UINT32 &value )
{
	if(( text == nullptr ) || ( *text == '\0' ))
	{
		return false;
	}

	char *end = nullptr;
	unsigned long v = strtoul( text, &end, 0 );
	if(( end == text ) || ( *end != '\0' ) || ( v > 0xFFFFFFFFul ))
	{
		return false;
	}

	value = static_cast<UINT32>( v );
	return true;
}

static bool ParsePcList( const std::string &csv, std::vector<ADDRESS> &pcs )
{
	pcs.clear( );
	if( csv.empty( ))
	{
		return true;
	}

	size_t pos = 0;
	while( pos < csv.size( ))
	{
		size_t comma = csv.find( ',', pos );
		std::string tok = ( comma == std::string::npos ) ? csv.substr( pos ) : csv.substr( pos, comma - pos );
		while(( tok.empty( ) == false ) && std::isspace( static_cast<unsigned char>( tok.front( )))) tok.erase( tok.begin( ));
		while(( tok.empty( ) == false ) && std::isspace( static_cast<unsigned char>( tok.back( )))) tok.pop_back( );
		if( tok.empty( ) == false )
		{
			UINT32 v = 0;
			if( ParseUInt( tok.c_str( ), v ) == false )
			{
				fprintf( stderr, "Invalid PC in --watch-pc list: '%s'\n", tok.c_str( ));
				return false;
			}
			pcs.push_back( static_cast<ADDRESS>( v & 0xFFFF ));
		}
		if( comma == std::string::npos ) break;
		pos = comma + 1;
	}
	return true;
}

static bool ParsePcRange( const std::string &text, ADDRESS &start, ADDRESS &end )
{
	if( text.empty( ))
	{
		return false;
	}
	size_t sep = text.find( ':' );
	if( sep == std::string::npos )
	{
		sep = text.find( '-' );
	}
	if( sep == std::string::npos )
	{
		return false;
	}
	std::string a = text.substr( 0, sep );
	std::string b = text.substr( sep + 1 );
	UINT32 va = 0;
	UINT32 vb = 0;
	if(( ParseUInt( a.c_str( ), va ) == false ) || ( ParseUInt( b.c_str( ), vb ) == false ))
	{
		return false;
	}
	start = static_cast<ADDRESS>( va & 0xFFFF );
	end = static_cast<ADDRESS>( vb & 0xFFFF );
	if( start > end )
	{
		std::swap( start, end );
	}
	return true;
}

static bool ParseArgs( int argc, char *argv[], sConfig &cfg )
{
	for( int i = 1; i < argc; i++ )
	{
		const char *arg = argv[ i ];

		if( strncmp( arg, "--console=", 10 ) == 0 )
		{
			cfg.consolePath = arg + 10;
		}
		else if( strncmp( arg, "--max-steps=", 12 ) == 0 )
		{
			UINT32 v = 0;
			if( ParseUInt( arg + 12, v ) == false )
			{
				fprintf( stderr, "Invalid --max-steps value '%s'\n", arg + 12 );
				return false;
			}
			cfg.maxSteps = v;
		}
		else if( strncmp( arg, "--type=", 7 ) == 0 )
		{
			cfg.typedText = arg + 7;
		}
		else if( strncmp( arg, "--expect=", 9 ) == 0 )
		{
			cfg.expectText = arg + 9;
		}
		else if( strncmp( arg, "--forbid=", 9 ) == 0 )
		{
			cfg.forbidText = arg + 9;
		}
		else if( strncmp( arg, "--wait-text=", 12 ) == 0 )
		{
			cfg.waitText = arg + 12;
		}
		else if( strncmp( arg, "--final-contains=", 17 ) == 0 )
		{
			cfg.finalContains = arg + 17;
		}
		else if( strncmp( arg, "--final-forbid=", 15 ) == 0 )
		{
			cfg.finalForbid = arg + 15;
		}
			else if( strncmp( arg, "--module=", 9 ) == 0 )
		{
			const char *v = arg + 9;
			if(( std::strlen( v ) != 1 ) || ( v[ 0 ] < '1' ) || ( v[ 0 ] > '9' ))
			{
				fprintf( stderr, "Invalid --module value '%s' (expected single digit 1..9)\n", v );
				return false;
			}
			cfg.moduleSelect = v[ 0 ];
		}
		else if( strncmp( arg, "--final-delay=", 14 ) == 0 )
		{
			UINT32 v = 0;
			if( ParseUInt( arg + 14, v ) == false )
			{
				fprintf( stderr, "Invalid --final-delay value '%s'\n", arg + 14 );
				return false;
			}
			cfg.finalDelaySteps = v;
		}
		else if( strncmp( arg, "--pause-steps=", 14 ) == 0 )
		{
			UINT32 v = 0;
			if( ParseUInt( arg + 14, v ) == false )
			{
				fprintf( stderr, "Invalid --pause-steps value '%s'\n", arg + 14 );
				return false;
			}
			cfg.pauseSteps = v;
		}
		else if( strncmp( arg, "--wait-steps=", 13 ) == 0 )
		{
			UINT32 v = 0;
			if( ParseUInt( arg + 13, v ) == false )
			{
				fprintf( stderr, "Invalid --wait-steps value '%s'\n", arg + 13 );
				return false;
			}
			cfg.waitSteps = v;
		}
		else if( strcmp( arg, "--no-enter" ) == 0 )
		{
			cfg.appendEnter = false;
		}
		else if( strcmp( arg, "--require-prompt-advance" ) == 0 )
		{
			cfg.requirePromptAdvance = true;
		}
			else if( strcmp( arg, "--verbose" ) == 0 )
			{
				cfg.verbose = true;
			}
		else if( strcmp( arg, "--no-verify-cmd-buffer" ) == 0 )
		{
			cfg.verifyCmdBuffer = false;
		}
			else if( strncmp( arg, "--dsk1=", 7 ) == 0 )
			{
				cfg.dsk1Path = arg + 7;
			}
			else if( strncmp( arg, "--watch-pc=", 11 ) == 0 )
			{
				cfg.watchPcCsv = arg + 11;
			}
			else if( strncmp( arg, "--watch-range=", 14 ) == 0 )
			{
				cfg.watchRange = arg + 14;
			}
			else if( strncmp( arg, "--break-pc=", 11 ) == 0 )
			{
				cfg.breakPc = arg + 11;
			}
			else if( strncmp( arg, "--break-pc-hit=", 15 ) == 0 )
			{
				UINT32 v = 0;
				if( ParseUInt( arg + 15, v ) == false )
				{
					fprintf( stderr, "Invalid --break-pc-hit value '%s'\n", arg + 15 );
					return false;
				}
				if( v == 0 )
				{
					fprintf( stderr, "--break-pc-hit must be >= 1\n" );
					return false;
				}
				cfg.breakPcHitTarget = v;
			}
			else if( strncmp( arg, "--break-bank=", 13 ) == 0 )
			{
				UINT32 v = 0;
				if( ParseUInt( arg + 13, v ) == false )
				{
					fprintf( stderr, "Invalid --break-bank value '%s'\n", arg + 13 );
					return false;
				}
				cfg.breakBank = static_cast<int>( v & 0xFFFF );
			}
			else if( arg[ 0 ] == '-' )
			{
				fprintf( stderr, "Unknown option '%s'\n", arg );
			return false;
		}
		else
		{
			cfg.cartridgePath = arg;
		}
	}

		if( cfg.cartridgePath.empty( ))
		{
			fprintf( stderr, "Usage: ti-itest [--console=<console.ctg>] [--dsk1=<image.dsk>] [--max-steps=<n>] [--module=<1..9>] [--type=<text>] [--expect=<text>] [--forbid=<text>] [--wait-text=<text>] [--wait-steps=<n>] [--final-delay=<n>] [--final-contains=<text>] [--final-forbid=<text>] [--pause-steps=<n>] [--watch-pc=<a,b,...>] [--watch-range=<start:end>] [--break-pc=<addr>] [--break-pc-hit=<n>] [--break-bank=<n>] [--no-enter] [--no-verify-cmd-buffer] [--require-prompt-advance] [--verbose] <cartridge.ctg>\n" );
			return false;
		}

	return true;
}

static std::vector<ADDRESS> gWatchPCs;
static std::vector<UINT64>  gWatchHits;
static bool gWatchRangeEnable = false;
static ADDRESS gWatchRangeStart = 0;
static ADDRESS gWatchRangeEnd = 0;
static std::map<ADDRESS, UINT64> gWatchRangeHits;
static bool gBreakPcEnable = false;
static ADDRESS gBreakPc = 0;
static bool gBreakPcHit = false;
static UINT32 gBreakPcHitTarget = 1;
static int gBreakBank = -1;
static UINT32 gBreakPcSeen = 0;
static constexpr size_t kRecentPcCount = 32;
static ADDRESS gRecentPcs[ kRecentPcCount ] = { 0 };
static UINT32 gRecentPcIndex = 0;
static UINT32 gRecentPcSeen = 0;

static void StepMany( cItestTI994A &computer, UINT32 count )
{
	if( gBreakPcHit )
	{
		return;
	}
	iTMS9900 *cpu = computer.GetCPU( );
	for( UINT32 i = 0; i < count; i++ )
	{
		if( cpu != nullptr )
		{
			ADDRESS pc = cpu->GetPC( );
			gRecentPcs[ gRecentPcIndex ] = pc;
			gRecentPcIndex = ( gRecentPcIndex + 1 ) % kRecentPcCount;
			if( gRecentPcSeen < kRecentPcCount )
			{
				gRecentPcSeen++;
			}
			if( gBreakPcEnable && ( pc == gBreakPc ))
			{
				bool bankMatch = true;
				if( gBreakBank >= 0 )
				{
					if(( pc >= 0x6000 ) && ( pc < 0x7000 ))
					{
						bankMatch = ( computer.GetCpuRegionBank( 6 ) == gBreakBank );
					}
					else if(( pc >= 0x7000 ) && ( pc < 0x8000 ))
					{
						bankMatch = ( computer.GetCpuRegionBank( 7 ) == gBreakBank );
					}
					else
					{
						bankMatch = false;
					}
				}
				if( bankMatch )
				{
					gBreakPcSeen++;
					if( gBreakPcSeen >= gBreakPcHitTarget )
					{
						gBreakPcHit = true;
						break;
					}
				}
			}
			for( size_t idx = 0; idx < gWatchPCs.size( ); idx++ )
			{
				if( pc == gWatchPCs[ idx ] )
				{
					gWatchHits[ idx ]++;
				}
			}
			if( gWatchRangeEnable && ( pc >= gWatchRangeStart ) && ( pc <= gWatchRangeEnd ))
			{
				gWatchRangeHits[ pc ]++;
			}
		}
		computer.StepWithTiming( );
	}
}

static std::string ReadTextScreen( cItestTI994A &computer, UINT8 bias )
{
	cTMS9918A *vdp = computer.GetVDPImpl( );
	UINT8 *vram = computer.GetVideoMemory( );
	if(( vdp == nullptr ) || ( vram == nullptr ))
	{
		return { };
	}

	ADDRESS base = vdp->GetImageTable( );
	int width = ( vdp->GetMode( ) == VDP_MODE_TEXT ) ? 40 : 32;
	int height = 24;

	std::string out;
	out.reserve( static_cast<size_t>( width * height + height ));

	for( int row = 0; row < height; row++ )
	{
		for( int col = 0; col < width; col++ )
		{
			UINT8 code = vram[( base + row * width + col ) & 0x3FFF ];
			UINT8 adjusted = static_cast<UINT8>( code - bias );
			char ch = ( std::isprint( adjusted ) != 0 ) ? static_cast<char>( adjusted ) : ' ';
			out.push_back( ch );
		}
		out.push_back( '\n' );
	}

	return out;
}

static int CountPromptRows( const std::string &screen )
{
	int count = 0;
	size_t pos = 0;
	while( pos < screen.size( ))
	{
		size_t eol = screen.find( '\n', pos );
		if( eol == std::string::npos )
		{
			eol = screen.size( );
		}
		if(( eol > pos ) && ( screen[ pos ] == '>' ))
		{
			count++;
		}
		pos = ( eol < screen.size( )) ? ( eol + 1 ) : eol;
	}
	return count;
}

static bool WaitForPromptAdvance( cItestTI994A &computer, int baselineCount, UINT32 maxSteps, UINT32 pollInterval, bool verbose )
{
	UINT32 steps = 0;
	while( steps < maxSteps )
	{
		StepMany( computer, pollInterval );
		steps += pollInterval;

		std::string screen0 = ReadTextScreen( computer, 0x00 );
		int now = CountPromptRows( screen0 );
		if( now > baselineCount )
		{
			return true;
		}
		if( verbose && (( steps % ( pollInterval * 50 )) == 0 ))
		{
			fprintf( stdout, "[itest] waiting for prompt advance (%d -> %d, steps=%u)\n", baselineCount, now, steps );
		}
	}
	return false;
}

static bool WaitForPromptAndClear( cItestTI994A &computer, int baselineCount, ADDRESS cmdBase, UINT32 maxSteps, UINT32 pollInterval, bool verbose )
{
	cTMS9918A *vdp = computer.GetVDPImpl( );
	UINT8 *vram = computer.GetVideoMemory( );
	if(( vdp == nullptr ) || ( vram == nullptr ))
	{
		return false;
	}
	(void) vdp;

	UINT32 steps = 0;
	while( steps < maxSteps )
	{
		StepMany( computer, pollInterval );
		steps += pollInterval;
		std::string screen0 = ReadTextScreen( computer, 0x00 );
		int now = CountPromptRows( screen0 );
		UINT8 first = vram[ cmdBase & 0x3FFF ];
		if(( now > baselineCount ) && ( first == 0 ))
		{
			return true;
		}
		if( verbose && (( steps % ( pollInterval * 50 )) == 0 ))
		{
			fprintf( stdout, "[itest] waiting for prompt+clear (%d -> %d, first=%02X, steps=%u)\n", baselineCount, now, first, steps );
		}
	}
	return false;
}

static UINT8 NormalizeTypedChar( char ch )
{
	switch( ch )
	{
		case '\r':
		case '\n':
			return 0;
		default:
			if( std::isalpha( static_cast<unsigned char>( ch )))
			{
				return static_cast<UINT8>( std::toupper( static_cast<unsigned char>( ch )));
			}
			return static_cast<UINT8>( static_cast<unsigned char>( ch ));
	}
}

static bool WaitForVramPrefix( cItestTI994A &computer, ADDRESS base, const std::vector<UINT8> &expected, UINT32 maxSteps, UINT32 pollInterval )
{
	cTMS9918A *vdp = computer.GetVDPImpl( );
	UINT8 *vram = computer.GetVideoMemory( );
	if(( vdp == nullptr ) || ( vram == nullptr ))
	{
		return false;
	}
	(void) vdp;

	UINT32 steps = 0;
	while( steps < maxSteps )
	{
		bool match = true;
		for( size_t i = 0; i < expected.size( ); i++ )
		{
			if( vram[( base + static_cast<ADDRESS>( i )) & 0x3FFF ] != expected[ i ] )
			{
				match = false;
				break;
			}
		}
		if( match )
		{
			return true;
		}
		StepMany( computer, pollInterval );
		steps += pollInterval;
	}

	return false;
}

static void DumpVramWindow( cItestTI994A &computer, ADDRESS base, size_t count )
{
	UINT8 *vram = computer.GetVideoMemory( );
	if( vram == nullptr )
	{
		return;
	}

	fprintf( stdout, "VRAM %04X..%04X:", base, static_cast<unsigned>( base + count ));
	for( size_t i = 0; i < count; i++ )
	{
		if(( i % 16 ) == 0 )
		{
			fprintf( stdout, "\n  %04X: ", static_cast<unsigned>( base + i ));
		}
		fprintf( stdout, "%02X ", vram[( base + static_cast<ADDRESS>( i )) & 0x3FFF ] );
	}
	fprintf( stdout, "\n" );
}

static void DumpBreakSnapshot( cItestTI994A &computer )
{
	iTMS9900 *cpu = computer.GetCPU( );
	UINT8 *vram = computer.GetVideoMemory( );
	if( cpu == nullptr )
	{
		fprintf( stdout, "BREAK_SNAPSHOT cpu=unavailable\n" );
		return;
	}

	const ADDRESS pc = cpu->GetPC( );
	const ADDRESS wp = cpu->GetWP( );
	const UINT16 st = cpu->GetST( );
	const int cart6 = computer.GetCpuRegionBank( 6 );
	const int cart7 = computer.GetCpuRegionBank( 7 );
	fprintf( stdout, "BREAK_HIT pc=%04X wp=%04X st=%04X cart6=%d cart7=%d\n", pc, wp, st, cart6, cart7 );
	if( gBreakPcEnable )
	{
		fprintf( stdout, "BREAK_HIT_COUNT seen=%u target=%u\n", gBreakPcSeen, gBreakPcHitTarget );
	}

	fprintf( stdout, "BREAK_RECENT_PC" );
	for( UINT32 i = 0; i < gRecentPcSeen; i++ )
	{
		UINT32 idx = ( gRecentPcIndex + kRecentPcCount - gRecentPcSeen + i ) % kRecentPcCount;
		fprintf( stdout, " %04X", gRecentPcs[ idx ] );
	}
	fprintf( stdout, "\n" );

	fprintf( stdout, "BREAK_REGS" );
	for( int i = 0; i < 16; i++ )
	{
		const ADDRESS a = static_cast<ADDRESS>( wp + static_cast<ADDRESS>( i * 2 ));
		const UINT16 v = cpuMemory.ReadWord( a );
		fprintf( stdout, " r%d=%04X", i, v );
	}
	fprintf( stdout, "\n" );

	fprintf( stdout, "BREAK_CPU_8330_834F" );
	for( ADDRESS a = 0x8330; a <= 0x834F; a++ )
	{
		fprintf( stdout, " %02X", cpuMemory.ReadByte( a ));
	}
	fprintf( stdout, "\n" );

	fprintf( stdout, "BREAK_CPU_8350_837F" );
	for( ADDRESS a = 0x8350; a <= 0x837F; a++ )
	{
		fprintf( stdout, " %02X", cpuMemory.ReadByte( a ));
	}
	fprintf( stdout, "\n" );

	fprintf( stdout, "BREAK_CPU_8380_83BF" );
	for( ADDRESS a = 0x8380; a <= 0x83BF; a++ )
	{
		fprintf( stdout, " %02X", cpuMemory.ReadByte( a ));
	}
	fprintf( stdout, "\n" );

	fprintf( stdout, "BREAK_CPU_83C0_83FF" );
	for( ADDRESS a = 0x83C0; a <= 0x83FF; a++ )
	{
		fprintf( stdout, " %02X", cpuMemory.ReadByte( a ));
	}
	fprintf( stdout, "\n" );

	if( vram != nullptr )
	{
		fprintf( stdout, "BREAK_VRAM_0620_06CF" );
		for( ADDRESS a = 0x0620; a <= 0x06CF; a++ )
		{
			fprintf( stdout, " %02X", vram[ a & 0x3FFF ] );
		}
		fprintf( stdout, "\n" );

		fprintf( stdout, "BREAK_VRAM_0700_077F" );
		for( ADDRESS a = 0x0700; a <= 0x077F; a++ )
		{
			fprintf( stdout, " %02X", vram[ a & 0x3FFF ] );
		}
		fprintf( stdout, "\n" );

		fprintf( stdout, "BREAK_VRAM_13D0_13EF" );
		for( ADDRESS a = 0x13D0; a <= 0x13EF; a++ )
		{
			fprintf( stdout, " %02X", vram[ a & 0x3FFF ] );
		}
		fprintf( stdout, "\n" );

		fprintf( stdout, "BREAK_VRAM_1428_14E7" );
		for( ADDRESS a = 0x1428; a <= 0x14E7; a++ )
		{
			fprintf( stdout, " %02X", vram[ a & 0x3FFF ] );
		}
		fprintf( stdout, "\n" );

		fprintf( stdout, "BREAK_VRAM_0780_07BF" );
		for( ADDRESS a = 0x0780; a <= 0x07BF; a++ )
		{
			fprintf( stdout, " %02X", vram[ a & 0x3FFF ] );
		}
		fprintf( stdout, "\n" );

		fprintf( stdout, "BREAK_VRAM_10E0_111F" );
		for( ADDRESS a = 0x10E0; a <= 0x111F; a++ )
		{
			fprintf( stdout, " %02X", vram[ a & 0x3FFF ] );
		}
		fprintf( stdout, "\n" );

		fprintf( stdout, "BREAK_VRAM_2B00_2B7F" );
		for( ADDRESS a = 0x2B00; a <= 0x2B7F; a++ )
		{
			fprintf( stdout, " %02X", vram[ a & 0x3FFF ] );
		}
		fprintf( stdout, "\n" );
	}
}

static bool WaitForText( cItestTI994A &computer, const char *needle, UINT32 maxSteps, UINT32 pollInterval, bool verbose )
{
	UINT32 steps = 0;
	while( steps < maxSteps )
	{
		if( gBreakPcHit )
		{
			return false;
		}
		StepMany( computer, pollInterval );
		steps += pollInterval;

		std::string screen0 = ReadTextScreen( computer, 0x00 );
		std::string screen60 = ReadTextScreen( computer, 0x60 );
		if(( screen0.find( needle ) != std::string::npos ) || ( screen60.find( needle ) != std::string::npos ))
		{
			return true;
		}

		if( verbose && (( steps % ( pollInterval * 50 )) == 0 ))
		{
			fprintf( stdout, "[itest] waiting for '%s' (steps=%u)\n", needle, steps );
		}
	}

	return false;
}

static void DumpScreenDebug( cItestTI994A &computer )
{
	cTMS9918A *vdp = computer.GetVDPImpl( );
	UINT8 *vram = computer.GetVideoMemory( );
	if(( vdp == nullptr ) || ( vram == nullptr ))
	{
		return;
	}

	ADDRESS base = vdp->GetImageTable( );
	fprintf( stdout, "VDP mode=%d image_table=%04X regs2=%02X regs1=%02X\n",
		vdp->GetMode( ), base, vdp->ReadRegister( 2 ), vdp->ReadRegister( 1 ));

	fprintf( stdout, "Name table bytes [0..95]:\n" );
	for( int i = 0; i < 96; i++ )
	{
		fprintf( stdout, "%02X%s", vram[( base + i ) & 0x3FFF ], (( i & 0x0F ) == 0x0F ) ? "\n" : " " );
	}
	fprintf( stdout, "\nDecoded (bias 0x00):\n%s\n", ReadTextScreen( computer, 0x00 ).c_str( ));
	fprintf( stdout, "Decoded (bias 0x60):\n%s\n", ReadTextScreen( computer, 0x60 ).c_str( ));
}

static sKeyCombo MapAscii( char ch )
{
	sKeyCombo combo;
	combo.valid = true;

	switch( ch )
	{
		case '\r':
		case '\n': combo.key1 = VK_ENTER; break;
		case ' ': combo.key1 = VK_SPACE; break;
		case ',': combo.key1 = VK_COMMA; break;
		case '.': combo.key1 = VK_PERIOD; break;
		case '/': combo.key1 = VK_DIVIDE; break;
		case ';': combo.key1 = VK_SEMICOLON; break;
		case '=': combo.key1 = VK_EQUALS; break;
		case ':': combo.key1 = VK_SHIFT; combo.key2 = VK_SEMICOLON; break;
		case '+': combo.key1 = VK_SHIFT; combo.key2 = VK_EQUALS; break;
		case '<': combo.key1 = VK_SHIFT; combo.key2 = VK_COMMA; break;
		case '>': combo.key1 = VK_SHIFT; combo.key2 = VK_PERIOD; break;
		case '(': combo.key1 = VK_SHIFT; combo.key2 = VK_9; break;
		case ')': combo.key1 = VK_SHIFT; combo.key2 = VK_0; break;
		case '-': combo.key1 = VK_SHIFT; combo.key2 = VK_DIVIDE; break;
		case '#': combo.key1 = VK_SHIFT; combo.key2 = VK_3; break;
		case '$': combo.key1 = VK_SHIFT; combo.key2 = VK_4; break;
		case '^': combo.key1 = VK_SHIFT; combo.key2 = VK_6; break;
		case '"': combo.key1 = VK_FCTN; combo.key2 = VK_P; break;
		default:
			if( std::isalpha( static_cast<unsigned char>( ch )))
			{
				char up = static_cast<char>( std::toupper( static_cast<unsigned char>( ch )));
				VIRTUAL_KEY_E letter = static_cast<VIRTUAL_KEY_E>( VK_A + ( up - 'A' ));
				if( std::isupper( static_cast<unsigned char>( ch )))
				{
					combo.key1 = VK_SHIFT;
					combo.key2 = letter;
				}
				else
				{
					combo.key1 = letter;
				}
			}
			else if( std::isdigit( static_cast<unsigned char>( ch )))
			{
				combo.key1 = static_cast<VIRTUAL_KEY_E>( VK_0 + ( ch - '0' ));
			}
			else
			{
				combo.valid = false;
			}
			break;
	}

	return combo;
}

static void PressCombo( cItestTI994A &computer, int &sym, const sKeyCombo &combo, UINT32 holdSteps, UINT32 gapSteps, bool verbose, char displayCh )
{
	iTMS9901 *pic = computer.GetPIC( );
	iTMS9900 *cpu = computer.GetCPU( );
	UINT8 keyvalBefore = cpuMemory.ReadByte( 0x8375 );
	UINT8 statusBefore = cpuMemory.ReadByte( 0x837C );
	ADDRESS pcBefore = cpu ? cpu->GetPC( ) : 0;
	ADDRESS wpBefore = cpu ? cpu->GetWP( ) : 0;
	int cartBefore = computer.GetCpuRegionBank( 6 );
	pic->VKeysDown( sym, combo.key1, combo.key2 );
	StepMany( computer, holdSteps );
	UINT8 keyvalDuring = cpuMemory.ReadByte( 0x8375 );
	UINT8 statusDuring = cpuMemory.ReadByte( 0x837C );
	ADDRESS pcDuring = cpu ? cpu->GetPC( ) : 0;
	ADDRESS wpDuring = cpu ? cpu->GetWP( ) : 0;
	int cartDuring = computer.GetCpuRegionBank( 6 );
	pic->VKeyUp( sym );
	StepMany( computer, gapSteps );
	UINT8 keyvalAfter = cpuMemory.ReadByte( 0x8375 );
	UINT8 statusAfter = cpuMemory.ReadByte( 0x837C );
	ADDRESS pcAfter = cpu ? cpu->GetPC( ) : 0;
	ADDRESS wpAfter = cpu ? cpu->GetWP( ) : 0;
	int cartAfter = computer.GetCpuRegionBank( 6 );
	if( verbose )
	{
		fprintf( stdout,
			"[itest] key '%c' sym=%d keyval=%02X/%02X/%02X status=%02X/%02X/%02X pc=%04X/%04X/%04X wp=%04X/%04X/%04X cart=%d/%d/%d\n",
			std::isprint( static_cast<unsigned char>( displayCh )) ? displayCh : '.',
			sym,
			keyvalBefore, keyvalDuring, keyvalAfter,
			statusBefore, statusDuring, statusAfter,
			pcBefore, pcDuring, pcAfter,
			wpBefore, wpDuring, wpAfter,
			cartBefore, cartDuring, cartAfter );
	}

	sym = ( sym + 1 ) & 0x1FF;
	if( sym == 0 )
	{
		sym = 1;
	}
}

static bool TypeAscii(
	cItestTI994A &computer,
	const std::string &text,
	int &sym,
	bool verbose,
	UINT32 pauseSteps,
	const std::string &waitText,
	UINT32 waitSteps,
	bool verifyCmdBuffer )
{
	const ADDRESS cmdBase = 0x2B00;
	std::vector<UINT8> expected;
	expected.reserve( text.size( ));
	int pendingPromptBaseline = -1;

	for( char ch : text )
	{
		if( gBreakPcHit )
		{
			return true;
		}
		if( static_cast<unsigned char>( ch ) == 0x01 )
		{
			if( verbose )
			{
				fprintf( stdout, "[itest] pause marker: stepping %u cycles\n", pauseSteps );
			}
			StepMany( computer, pauseSteps );
			continue;
		}
		if( static_cast<unsigned char>( ch ) == 0x02 )
		{
			if( waitText.empty( ))
			{
				fprintf( stderr, "FAIL: wait marker used but --wait-text is empty\n" );
				return false;
			}
			UINT32 budget = ( waitSteps > 0 ) ? waitSteps : 4000000;
			if( verbose )
			{
				fprintf( stdout, "[itest] wait marker: waiting for '%s' (%u cycles budget)\n",
					waitText.c_str( ), budget );
			}
			if( WaitForText( computer, waitText.c_str( ), budget, 5000, verbose ) == false )
			{
				fprintf( stderr, "FAIL: wait marker did not observe '%s'\n", waitText.c_str( ));
				return false;
			}
			continue;
		}
		if( static_cast<unsigned char>( ch ) == 0x03 )
		{
			if( pendingPromptBaseline < 0 )
			{
				fprintf( stderr, "FAIL: prompt-advance marker used without a preceding Enter\n" );
				return false;
			}
			UINT32 budget = ( waitSteps > 0 ) ? waitSteps : 4000000;
			if( verbose )
			{
				fprintf( stdout, "[itest] prompt marker: waiting for prompt advance from %d (%u cycles budget)\n",
					pendingPromptBaseline, budget );
			}
			if( WaitForPromptAdvance( computer, pendingPromptBaseline, budget, 5000, verbose ) == false )
			{
				fprintf( stderr, "FAIL: prompt marker did not observe prompt advance\n" );
				fprintf( stdout, "[itest] prompt-marker failure screen (bias=0x00):\n%s\n", ReadTextScreen( computer, 0x00 ).c_str( ));
				fprintf( stdout, "[itest] prompt-marker failure screen (bias=0x60):\n%s\n", ReadTextScreen( computer, 0x60 ).c_str( ));
				DumpBreakSnapshot( computer );
				return false;
			}
			pendingPromptBaseline = -1;
			continue;
		}

		sKeyCombo combo = MapAscii( ch );
		if( combo.valid == false )
		{
			fprintf( stderr, "Unsupported typed character 0x%02X\n", static_cast<unsigned>( static_cast<unsigned char>( ch )));
			return false;
		}

			UINT8 expectedByte = NormalizeTypedChar( ch );
			if(( ch == '\r' ) || ( ch == '\n' ))
			{
				pendingPromptBaseline = CountPromptRows( ReadTextScreen( computer, 0x00 ));
				PressCombo( computer, sym, combo, 60000, 150000, verbose, ch );
				expected.clear( );
			continue;
		}

			bool observed = false;
			for( int attempt = 0; attempt < 8; attempt++ )
			{
				UINT32 holdSteps = 20000;
				UINT32 gapSteps = 40000;
				if( ch == '#' )
				{
					holdSteps = 40000;
					gapSteps = 80000;
				}
				PressCombo( computer, sym, combo, holdSteps, gapSteps, verbose, ch );
				if( verifyCmdBuffer == false )
				{
					observed = true;
					break;
				}
				if( WaitForVramPrefix( computer, cmdBase, expected, 250000, 5000 ) &&
					WaitForVramPrefix( computer, cmdBase + static_cast<ADDRESS>( expected.size( )), { expectedByte }, 250000, 5000 ))
				{
					observed = true;
					break;
				}
			if( verbose )
			{
				fprintf( stdout, "[itest] retry key '%c' attempt %d\n",
					std::isprint( static_cast<unsigned char>( ch )) ? ch : '.',
					attempt + 1 );
			}
		}
		if( observed == false )
		{
			fprintf( stderr, "FAIL: typed key '%c' was not observed in VRAM command buffer\n",
				std::isprint( static_cast<unsigned char>( ch )) ? ch : '.' );
			if( verbose )
			{
				DumpVramWindow( computer, cmdBase, 32 );
			}
			return false;
		}

		expected.push_back( expectedByte );
	}
	return true;
}

static int RunTypedScenario( cItestTI994A &computer, const sConfig &cfg )
{
	const bool verbose = cfg.verbose;
	const UINT32 maxSteps = cfg.maxSteps;
	int sym = 1;

	// Boot banner requires one key to continue.
	if( WaitForText( computer, "PRESS ANY KEY", maxSteps / 3, 4000, verbose ) == false )
	{
		fprintf( stderr, "FAIL: did not reach startup banner\n" );
		if( verbose )
		{
			DumpScreenDebug( computer );
		}
		return 2;
	}
	bool menuReady = false;
	for( char trigger : std::string(" \r1") )
	{
		PressCombo( computer, sym, MapAscii( trigger ), 7000, 14000, verbose, trigger );
		if( WaitForText( computer, "TI BASIC", maxSteps / 8, 4000, verbose ))
		{
			menuReady = true;
			break;
		}
	}

	// Wait for module selection menu.
	if( menuReady == false )
	{
		fprintf( stderr, "FAIL: did not reach TI BASIC module menu\n" );
		if( verbose )
		{
			DumpScreenDebug( computer );
		}
		return 3;
	}

	// Select requested module entry.
	PressCombo( computer, sym, MapAscii( cfg.moduleSelect ), 5000, 12000, verbose, cfg.moduleSelect );

	if(( cfg.moduleSelect != '1' ) &&
		( WaitForText( computer, "MS BASIC", maxSteps / 2, 5000, verbose ) == false ))
	{
		fprintf( stderr, "FAIL: did not reach MS BASIC screen\n" );
		return 4;
	}
	bool promptVisible = WaitForText( computer, "> ", maxSteps / 4, 5000, verbose );
	if( promptVisible == false )
	{
		promptVisible = WaitForText( computer, ">", maxSteps / 8, 5000, verbose );
	}
	if( promptVisible == false )
	{
		fprintf( stderr, "FAIL: prompt was not visible before typing\n" );
		if( verbose )
		{
			DumpScreenDebug( computer );
			DumpBreakSnapshot( computer );
		}
		return 4;
	}
	const int promptBaseline = CountPromptRows( ReadTextScreen( computer, 0x00 ));

	std::string sendText = cfg.typedText;
	if( cfg.appendEnter )
	{
		sendText.push_back( '\r' );
	}
	bool verifyCmdBuffer = ( cfg.moduleSelect != '1' ) && cfg.verifyCmdBuffer;
	if( TypeAscii( computer, sendText, sym, verbose, cfg.pauseSteps, cfg.waitText, cfg.waitSteps, verifyCmdBuffer ) == false )
	{
		return 5;
	}
	if( gBreakPcHit )
	{
		DumpBreakSnapshot( computer );
		return 0;
	}

	if( cfg.expectText.empty( ) == false )
	{
		if( WaitForText( computer, cfg.expectText.c_str( ), maxSteps / 2, 5000, verbose ) == false )
		{
			fprintf( stderr, "FAIL: expected text '%s' was not rendered on screen\n", cfg.expectText.c_str( ));
			if( verbose )
			{
				std::string screen0 = ReadTextScreen( computer, 0x00 );
				std::string screen60 = ReadTextScreen( computer, 0x60 );
				fprintf( stdout, "Screen snapshot (bias=0x00):\n%s\n", screen0.c_str( ));
				fprintf( stdout, "Screen snapshot (bias=0x60):\n%s\n", screen60.c_str( ));
			}
			return 6;
		}
	}

	if( cfg.requirePromptAdvance )
	{
		if( WaitForPromptAdvance( computer, promptBaseline, maxSteps / 3, 5000, verbose ) == false )
		{
			fprintf( stderr, "FAIL: prompt did not advance after submit\n" );
			return 7;
		}
	}

	if( cfg.forbidText.empty( ) == false )
	{
		std::string screen0 = ReadTextScreen( computer, 0x00 );
		if( screen0.find( cfg.forbidText ) != std::string::npos )
		{
			fprintf( stderr, "FAIL: forbidden text '%s' is present on screen\n", cfg.forbidText.c_str( ));
			return 8;
		}
	}

	if( cfg.finalDelaySteps > 0 )
	{
		StepMany( computer, cfg.finalDelaySteps );
	}
	if( gBreakPcHit )
	{
		DumpBreakSnapshot( computer );
		return 0;
	}
	if(( cfg.finalContains.empty( ) == false ) || ( cfg.finalForbid.empty( ) == false ))
	{
		std::string finalScreen = ReadTextScreen( computer, 0x00 );
		if(( cfg.finalContains.empty( ) == false ) &&
			( finalScreen.find( cfg.finalContains ) == std::string::npos ))
		{
			fprintf( stderr, "FAIL: final screen missing required text '%s'\n", cfg.finalContains.c_str( ));
			if( verbose )
			{
				fprintf( stdout, "Final screen:\n%s\n", finalScreen.c_str( ));
			}
			return 9;
		}
		if(( cfg.finalForbid.empty( ) == false ) &&
			( finalScreen.find( cfg.finalForbid ) != std::string::npos ))
		{
			fprintf( stderr, "FAIL: final screen contains forbidden text '%s'\n", cfg.finalForbid.c_str( ));
			if( verbose )
			{
				fprintf( stdout, "Final screen:\n%s\n", finalScreen.c_str( ));
			}
			return 10;
		}
	}
	if( verbose )
	{
		std::string final0 = ReadTextScreen( computer, 0x00 );
		std::string final60 = ReadTextScreen( computer, 0x60 );
		fprintf( stdout, "[itest] final screen (bias=0x00):\n%s\n", final0.c_str( ));
		fprintf( stdout, "[itest] final screen (bias=0x60):\n%s\n", final60.c_str( ));
		iTMS9900 *cpu = computer.GetCPU( );
		if( cpu != nullptr )
		{
			fprintf( stdout, "[itest] final cpu pc=%04X wp=%04X st=%04X cart6=%d cart7=%d\n",
				cpu->GetPC( ), cpu->GetWP( ), cpu->GetST( ), computer.GetCpuRegionBank( 6 ), computer.GetCpuRegionBank( 7 ));
		}
	}

	fprintf( stdout, "PASS: typed '%s' and observed '%s' on screen\n",
		cfg.typedText.c_str( ), cfg.expectText.c_str( ));
	return 0;
}

} // namespace

void PrintUsage( )
{
	fprintf( stdout, "Usage: ti-itest [--console=<console.ctg>] [--dsk1=<image.dsk>] [--max-steps=<n>] [--module=<1..9>] [--type=<text>] [--expect=<text>] [--forbid=<text>] [--wait-text=<text>] [--wait-steps=<n>] [--final-delay=<n>] [--final-contains=<text>] [--final-forbid=<text>] [--pause-steps=<n>] [--watch-pc=<a,b,...>] [--watch-range=<start:end>] [--break-pc=<addr>] [--break-pc-hit=<n>] [--break-bank=<n>] [--no-enter] [--no-verify-cmd-buffer] [--require-prompt-advance] [--verbose] <cartridge.ctg>\n" );
}

int main( int argc, char *argv[] )
{
	sConfig cfg;
	if( ParseArgs( argc, argv, cfg ) == false )
	{
		return 1;
	}
	if( cfg.verbose )
	{
		verbose = 2;
	}
	if( ParsePcList( cfg.watchPcCsv, gWatchPCs ) == false )
	{
		return 1;
	}
	gWatchHits.assign( gWatchPCs.size( ), 0 );
	if( cfg.watchRange.empty( ) == false )
	{
		if( ParsePcRange( cfg.watchRange, gWatchRangeStart, gWatchRangeEnd ) == false )
		{
			fprintf( stderr, "Invalid --watch-range value '%s' (expected start:end)\n", cfg.watchRange.c_str( ));
			return 1;
		}
		gWatchRangeEnable = true;
		gWatchRangeHits.clear( );
	}
	gBreakPcEnable = false;
	gBreakPcHit = false;
	gBreakPcSeen = 0;
	gBreakPcHitTarget = 1;
	gBreakBank = cfg.breakBank;
	gRecentPcIndex = 0;
	gRecentPcSeen = 0;
	std::fill( std::begin( gRecentPcs ), std::end( gRecentPcs ), static_cast<ADDRESS>( 0 ));
	if( cfg.breakPc.empty( ) == false )
	{
		UINT32 v = 0;
		if( ParseUInt( cfg.breakPc.c_str( ), v ) == false )
		{
			fprintf( stderr, "Invalid --break-pc value '%s'\n", cfg.breakPc.c_str( ));
			return 1;
		}
		gBreakPc = static_cast<ADDRESS>( v & 0xFFFF );
		gBreakPcEnable = true;
		gBreakPcHitTarget = std::max<UINT32>( 1, cfg.breakPcHitTarget );
	}

	std::filesystem::path ctgFile = LocateFile( "cartridges", cfg.cartridgePath.c_str( ));
	if( ctgFile.empty( ))
	{
		ctgFile = LocateFile( ".", cfg.cartridgePath.c_str( ));
	}
	if( ctgFile.empty( ))
	{
		fprintf( stderr, "Unable to locate cartridge '%s'\n", cfg.cartridgePath.c_str( ));
		return 1;
	}

	cRefPtr<cCartridge> consoleROM = nullptr;
	if( cfg.consolePath.empty( ) == false )
	{
		std::filesystem::path consoleFile = LocateFile( "console", cfg.consolePath.c_str( ));
		if( consoleFile.empty( ))
		{
			consoleFile = LocateFile( ".", cfg.consolePath.c_str( ));
		}
		if( consoleFile.empty( ))
		{
			fprintf( stderr, "Unable to locate console ROM '%s'\n", cfg.consolePath.c_str( ));
			return 1;
		}
		consoleROM = new cCartridge( consoleFile.string( ));
	}

	cRefPtr<cItestTI994A> computer = new cItestTI994A( consoleROM );
	if( computer->GetConsole( ) == nullptr )
	{
		fprintf( stderr, "Unable to locate TI-99/4A console ROMs\n" );
		return 1;
	}

	if( cfg.dsk1Path.empty( ) == false )
	{
		cDiskDevice::DiskImage[ 0 ] = cfg.dsk1Path;
	}

	LoadDevices( computer, [=]( auto name )
	{
		(void) name;
		return true;
	});

	cRefPtr<cCartridge> cart = new cCartridge( ctgFile.string( ));
	computer->InsertCartridge( cart );

	int rc = RunTypedScenario( *computer, cfg );
	if( gWatchPCs.empty( ) == false )
	{
		for( size_t i = 0; i < gWatchPCs.size( ); i++ )
		{
			fprintf( stdout, "WATCH_PC %04X hits=%llu\n", gWatchPCs[ i ],
				static_cast<unsigned long long>( gWatchHits[ i ] ));
		}
	}
	if( gWatchRangeEnable )
	{
		fprintf( stdout, "WATCH_RANGE %04X-%04X unique=%zu\n",
			gWatchRangeStart, gWatchRangeEnd, gWatchRangeHits.size( ));
		for( const auto &it : gWatchRangeHits )
		{
			fprintf( stdout, "WATCH_RANGE_PC %04X hits=%llu\n", it.first,
				static_cast<unsigned long long>( it.second ));
		}
	}
	return rc;
}
