//----------------------------------------------------------------------------
//
// File:        ti-main.cpp
// Date:        23-Feb-1998
// Programmer:  Marc Rousseau
//
// Description:
//
// Copyright (c) 1998-2004 Marc Rousseau, All Rights Reserved.
//
// This program is free software; you can redistribute it and/or modify
// it under the terms of the GNU General Public License as published by
// the Free Software Foundation; either version 2 of the License, or
// (at your option) any later version.
//
// This program is distributed in the hope that it will be useful,
// but WITHOUT ANY WARRANTY; without even the implied warranty of
// MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
// GNU General Public License for more details.
//
// You should have received a copy of the GNU General Public License
// along with this program; if not, write to the Free Software
// Foundation, Inc., 59 Temple Place, Suite 330, Boston, MA  02111-1307, USA.
//
// Revision History:
//
//----------------------------------------------------------------------------

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cerrno>
#include <cctype>
#include <deque>
#include <iomanip>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>
#include "common.hpp"
#include "logger.hpp"
#include "tms9900.hpp"
#include "cartridge.hpp"
#include "ti994a-console.hpp"
#include "tms9918a-console.hpp"
#include "device-support.hpp"
#include "ti-disk.hpp"
#include "cf7+.hpp"
#include "screenio.hpp"
#include "option.hpp"
#include "support.hpp"
#include "memory.hpp"

DBG_REGISTER( __FILE__ );

static std::string consoleFile { };

bool ParseCF7( const char *arg, void * )
{
	FUNCTION_ENTRY( nullptr, "ParseCF7", true );

	cCF7::DiskImage = arg + 4;

	return true;
}

bool ParseConsole( const char *arg, void * )
{
	FUNCTION_ENTRY( nullptr, "ParseConsole", true );

	consoleFile = LocateFile( "console", arg + 8 );

	if( consoleFile.empty( ))
	{
		fprintf( stderr, "Unable to locate console file '%s'\n", arg + 8 );
	}

	return true;
}

bool ParseDisk( const char *arg, void * )
{
	FUNCTION_ENTRY( nullptr, "ParseDisk", true );

	arg += strlen( "dsk" );

	int disk = arg[ 0 ] - '1';
	if(( disk < 0 ) || ( disk > 2 ) || ( arg[ 1 ] != '=' ))
	{
		fprintf( stderr, "Disk must be either 1, 2, or 3\n" );
		return false;
	}

	cDiskDevice::DiskImage[ disk ] = arg + 2;

	return true;
}

bool IsType( const char *filename, const char *type )
{
	FUNCTION_ENTRY( nullptr, "IsType", true );

	size_t len = strlen( filename );
	const char *ptr = filename + len - 4;
	return ( strcmp( ptr, type ) == 0 ) ? true : false;
}

void PrintUsage( )
{
	FUNCTION_ENTRY( nullptr, "PrintUsage", true );

	fprintf( stdout, "Usage: ti99sim-console [options] [cartridge.ctg] [image.img]\n" );
	fprintf( stdout, "\n" );
}

static constexpr UINT32 MAX_HARNESS_TRANSFER = 4096;
static constexpr size_t HARNESS_TRACE_CAP = 512;
static std::deque<ADDRESS> gHarnessTrace;
static UINT64 gHarnessStepCounter = 0;

struct sHarnessKeyEvent
{
	UINT64 Step;
	int KeyCode;
	UINT32 Repeat;
	UINT32 Period;
};

static std::vector<sHarnessKeyEvent> gHarnessKeyEvents;

static void RecordHarnessPC( iComputer *computer )
{
	iTMS9900 *cpu = computer->GetCPU( );
	gHarnessTrace.push_back( cpu->GetPC( ));
	if( gHarnessTrace.size( ) > HARNESS_TRACE_CAP )
	{
		gHarnessTrace.pop_front( );
	}
}

static bool ParseUnsigned( const std::string &text, UINT32 &value );

static bool ParseHarnessKeyCode( const std::string &token, int &keyCode )
{
	if( token.empty( ))
	{
		return false;
	}

	if( token.size( ) == 1 )
	{
		keyCode = static_cast<unsigned char>( token[ 0 ] );
		return true;
	}

	UINT32 value;
	if( ParseUnsigned( token, value ) == false )
	{
		return false;
	}

	keyCode = static_cast<int>( value );
	return true;
}

static void ClearHarnessKeyEvents( )
{
	gHarnessKeyEvents.clear( );
}

static void QueueHarnessKeyEvent( UINT64 step, int keyCode, UINT32 repeat, UINT32 period )
{
	if( repeat == 0 )
	{
		repeat = 1;
	}
	if( period == 0 )
	{
		period = 1;
	}

	gHarnessKeyEvents.push_back( sHarnessKeyEvent{ step, keyCode, repeat, period });
	std::sort( gHarnessKeyEvents.begin( ), gHarnessKeyEvents.end( ),
		[]( const sHarnessKeyEvent &lhs, const sHarnessKeyEvent &rhs )
		{
			if( lhs.Step != rhs.Step ) return lhs.Step < rhs.Step;
			return lhs.KeyCode < rhs.KeyCode;
		});
}

static void ProcessHarnessKeyEvents( cConsoleTI994A *console )
{
	while(( gHarnessKeyEvents.empty( ) == false ) && ( gHarnessKeyEvents.front( ).Step <= gHarnessStepCounter ))
	{
		sHarnessKeyEvent ev = gHarnessKeyEvents.front( );
		gHarnessKeyEvents.erase( gHarnessKeyEvents.begin( ));
		console->InjectKey( ev.KeyCode );

		if( ev.Repeat > 1 )
		{
			ev.Repeat--;
			ev.Step += ev.Period;
			QueueHarnessKeyEvent( ev.Step, ev.KeyCode, ev.Repeat, ev.Period );
		}
	}
}

static void HarnessStep( cConsoleTI994A *console, iComputer *computer )
{
	ProcessHarnessKeyEvents( console );
	RecordHarnessPC( computer );
	computer->Step( );
	gHarnessStepCounter++;
}

static std::string ToLower( std::string text )
{
	for( auto &ch : text )
	{
		ch = static_cast<char>( tolower( static_cast<unsigned char>( ch )));
	}
	return text;
}

static bool ParseUnsigned( const std::string &text, UINT32 &value )
{
	if( text.empty( ))
	{
		return false;
	}

	errno = 0;
	char *end = nullptr;
	unsigned long parsed = strtoul( text.c_str( ), &end, 0 );
	if(( errno != 0 ) || ( end == text.c_str( )) || ( *end != '\0' ) || ( parsed > 0xFFFFFFFFul ))
	{
		return false;
	}

	value = static_cast<UINT32>( parsed );
	return true;
}

static bool ReadUnsigned( std::istringstream &stream, UINT32 &value )
{
	std::string token;
	if( !( stream >> token ))
	{
		return false;
	}
	return ParseUnsigned( token, value );
}

static bool IsValidRange( UINT32 start, UINT32 length, UINT32 limit )
{
	if(( length == 0 ) || ( start >= limit ) || ( length > limit ) || ( length > MAX_HARNESS_TRANSFER ))
	{
		return false;
	}

	return start + length <= limit;
}

static std::string HexValue( UINT32 value, int width )
{
	std::ostringstream out;
	out << std::uppercase << std::hex << std::setfill( '0' ) << std::setw( width ) << value;
	return out.str( );
}

static std::string HexDump( const UINT8 *data, size_t length )
{
	std::ostringstream out;
	out << std::uppercase << std::hex << std::setfill( '0' );
	for( size_t i = 0; i < length; i++ )
	{
		out << std::setw( 2 ) << static_cast<unsigned>( data[ i ] );
	}
	return out.str( );
}

static bool ReadByteList( std::istringstream &stream, std::vector<UINT8> &bytes )
{
	std::string token;
	while( stream >> token )
	{
		UINT32 value;
		if(( ParseUnsigned( token, value ) == false ) || ( value > 0xFF ))
		{
			return false;
		}
		bytes.push_back( static_cast<UINT8>( value ));
	}
	return !bytes.empty( );
}

static void PrintRegisters( iComputer *computer )
{
	iTMS9900 *cpu = computer->GetCPU( );

	std::cout << "OK "
		<< "PC=" << HexValue( cpu->GetPC( ), 4 ) << ' '
		<< "WP=" << HexValue( cpu->GetWP( ), 4 ) << ' '
		<< "ST=" << HexValue( cpu->GetST( ), 4 ) << ' '
		<< "CLKS=" << cpu->GetClocks( ) << ' '
		<< "ICNT=" << cpu->GetCounter( ) << ' '
		<< "GROM=" << HexValue( computer->GetGromAddress( ), 4 )
		<< '\n';
}

static void PrintAllRegisters( iComputer *computer )
{
	iTMS9900 *cpu = computer->GetCPU( );
	ADDRESS wp = cpu->GetWP( );
	std::cout << "OK "
		<< "PC=" << HexValue( cpu->GetPC( ), 4 ) << ' '
		<< "WP=" << HexValue( wp, 4 ) << ' '
		<< "ST=" << HexValue( cpu->GetST( ), 4 );
	for( int i = 0; i < 16; i++ )
	{
		UINT16 reg = cpuMemory.ReadWord( static_cast<UINT16>( wp + i * 2 ));
		std::cout << ' ' << "R" << i << '=' << HexValue( reg, 4 );
	}
	std::cout << '\n';
}

static bool RunHarnessCommand( cConsoleTI994A *console, iComputer *computer, const std::string &line )
{
	std::istringstream stream( line );
	std::string command;
	if( !( stream >> command ))
	{
		return true;
	}

	command = ToLower( command );

	if(( command == "quit" ) || ( command == "exit" ))
	{
		std::cout << "OK\n";
		return false;
	}

	if( command == "help" )
	{
		std::cout << "OK commands=help,exit,reset,regs,regs_full,set_regs,clear_keys,clear_key_events,trace_last,harness_status,"
			"step,run_until_pc,key,key_queue,key_hold,type,peek_cpu,poke_cpu,peek_vram,poke_vram,peek_grom,poke_grom,load_image,save_image\n";
		return true;
	}

	if( command == "reset" )
	{
		computer->Reset( );
		gHarnessStepCounter = 0;
		gHarnessTrace.clear( );
		ClearHarnessKeyEvents( );
		std::cout << "OK\n";
		return true;
	}

	if( command == "regs" )
	{
		PrintRegisters( computer );
		return true;
	}

	if( command == "regs_full" )
	{
		PrintAllRegisters( computer );
		return true;
	}

	if( command == "set_regs" )
	{
		UINT32 pc;
		UINT32 wp;
		UINT32 st = 0;

		if(( ReadUnsigned( stream, pc ) == false ) || ( pc > 0xFFFF ) ||
		   ( ReadUnsigned( stream, wp ) == false ) || ( wp > 0xFFFF ))
		{
			std::cout << "ERR usage: set_regs <pc> <wp> [st]\n";
			return true;
		}

		std::string token;
		if( stream >> token )
		{
			if(( ParseUnsigned( token, st ) == false ) || ( st > 0xFFFF ))
			{
				std::cout << "ERR invalid st value\n";
				return true;
			}
		}
		else
		{
			st = computer->GetCPU( )->GetST( );
		}

		iTMS9900 *cpu = computer->GetCPU( );
		cpu->SetPC( static_cast<ADDRESS>( pc ));
		cpu->SetWP( static_cast<ADDRESS>( wp ));
		cpu->SetST( static_cast<UINT16>( st ));
		PrintRegisters( computer );
		return true;
	}

	if( command == "clear_keys" )
	{
		console->ClearKeyBuffer( );
		ClearHarnessKeyEvents( );
		std::cout << "OK\n";
		return true;
	}

	if( command == "clear_key_events" )
	{
		ClearHarnessKeyEvents( );
		std::cout << "OK\n";
		return true;
	}

	if( command == "trace_last" )
	{
		UINT32 count = 32;
		std::string token;
		if( stream >> token )
		{
			if(( ParseUnsigned( token, count ) == false ) || ( count == 0 ))
			{
				std::cout << "ERR invalid trace count\n";
				return true;
			}
		}
		if( count > HARNESS_TRACE_CAP )
		{
			count = static_cast<UINT32>( HARNESS_TRACE_CAP );
		}
		size_t have = gHarnessTrace.size( );
		size_t start = ( have > count ) ? ( have - count ) : 0;
		std::cout << "OK";
		for( size_t i = start; i < have; i++ )
		{
			std::cout << ' ' << HexValue( gHarnessTrace[ i ], 4 );
		}
		std::cout << '\n';
		return true;
	}

	if( command == "harness_status" )
	{
		std::cout << "OK "
			<< "step=" << gHarnessStepCounter << ' '
			<< "pending_keys=" << gHarnessKeyEvents.size( ) << '\n';
		return true;
	}

	if( command == "step" )
	{
		UINT32 count = 1;
		std::string token;
		if( stream >> token )
		{
			if(( ParseUnsigned( token, count ) == false ) || ( count == 0 ))
			{
				std::cout << "ERR invalid step count\n";
				return true;
			}
		}

		for( UINT32 i = 0; i < count; i++ )
		{
			HarnessStep( console, computer );
		}
		PrintRegisters( computer );
		return true;
	}

	if( command == "run_until_pc" )
	{
		UINT32 target;
		UINT32 maxSteps;
		if(( ReadUnsigned( stream, target ) == false ) || ( target > 0xFFFF ) || ( ReadUnsigned( stream, maxSteps ) == false ))
		{
			std::cout << "ERR usage: run_until_pc <pc> <max_steps>\n";
			return true;
		}

		iTMS9900 *cpu = computer->GetCPU( );
		UINT32 steps = 0;
		while(( cpu->GetPC( ) != static_cast<ADDRESS>( target )) && ( steps < maxSteps ))
		{
			HarnessStep( console, computer );
			steps++;
		}

		if( cpu->GetPC( ) == static_cast<ADDRESS>( target ))
		{
			std::cout << "OK steps=" << steps << ' ' << "PC=" << HexValue( cpu->GetPC( ), 4 ) << '\n';
		}
		else
		{
			std::cout << "ERR timeout PC=" << HexValue( cpu->GetPC( ), 4 ) << '\n';
		}
		return true;
	}

	if( command == "key" )
	{
		std::string token;
		if( !( stream >> token ))
		{
			std::cout << "ERR usage: key <code>\n";
			return true;
		}

		int keyCode = 0;
		if( ParseHarnessKeyCode( token, keyCode ) == false )
		{
			std::cout << "ERR invalid key value\n";
			return true;
		}

		console->InjectKey( keyCode );
		std::cout << "OK\n";
		return true;
	}

	if( command == "key_queue" )
	{
		UINT32 delay = 0;
		std::string keyToken;
		UINT32 repeat = 1;
		UINT32 period = 1;

		if(( ReadUnsigned( stream, delay ) == false ) || !( stream >> keyToken ))
		{
			std::cout << "ERR usage: key_queue <delay_steps> <code> [repeat] [period]\n";
			return true;
		}

		int keyCode = 0;
		if( ParseHarnessKeyCode( keyToken, keyCode ) == false )
		{
			std::cout << "ERR invalid key value\n";
			return true;
		}

		std::string token;
		if( stream >> token )
		{
			if(( ParseUnsigned( token, repeat ) == false ) || ( repeat == 0 ))
			{
				std::cout << "ERR invalid repeat value\n";
				return true;
			}
		}
		if( stream >> token )
		{
			if(( ParseUnsigned( token, period ) == false ) || ( period == 0 ))
			{
				std::cout << "ERR invalid period value\n";
				return true;
			}
		}

		QueueHarnessKeyEvent( gHarnessStepCounter + delay, keyCode, repeat, period );
		std::cout << "OK "
			<< "queued=1 "
			<< "repeat=" << repeat << ' '
			<< "period=" << period << ' '
			<< "step=" << ( gHarnessStepCounter + delay ) << '\n';
		return true;
	}

	if( command == "key_hold" )
	{
		std::string keyToken;
		UINT32 duration = 0;
		UINT32 period = 256;

		if( !( stream >> keyToken ) || ( ReadUnsigned( stream, duration ) == false ) || ( duration == 0 ))
		{
			std::cout << "ERR usage: key_hold <code> <duration_steps> [period_steps]\n";
			return true;
		}

		int keyCode = 0;
		if( ParseHarnessKeyCode( keyToken, keyCode ) == false )
		{
			std::cout << "ERR invalid key value\n";
			return true;
		}

		std::string token;
		if( stream >> token )
		{
			if(( ParseUnsigned( token, period ) == false ) || ( period == 0 ))
			{
				std::cout << "ERR invalid period value\n";
				return true;
			}
		}

		UINT32 repeat = ( duration + period - 1 ) / period;
		QueueHarnessKeyEvent( gHarnessStepCounter, keyCode, repeat, period );
		std::cout << "OK "
			<< "queued=1 "
			<< "repeat=" << repeat << ' '
			<< "period=" << period << ' '
			<< "duration=" << duration << '\n';
		return true;
	}

	if( command == "type" )
	{
		std::string text;
		std::getline( stream, text );
		if(( text.empty( ) == false ) && ( text[ 0 ] == ' ' ))
		{
			text.erase( 0, 1 );
		}

		for( char ch : text )
		{
			console->InjectKey( static_cast<unsigned char>( ch ));
		}
		std::cout << "OK count=" << text.size( ) << '\n';
		return true;
	}

	if(( command == "peek_cpu" ) || ( command == "peek_vram" ) || ( command == "peek_grom" ))
	{
		UINT32 address;
		UINT32 length;
		if(( ReadUnsigned( stream, address ) == false ) || ( ReadUnsigned( stream, length ) == false ))
		{
			std::cout << "ERR usage: " << command << " <address> <length>\n";
			return true;
		}

		UINT32 limit = ( command == "peek_vram" ) ? 0x4000 : 0x10000;
		if( IsValidRange( address, length, limit ) == false )
		{
			std::cout << "ERR invalid range\n";
			return true;
		}

		std::vector<UINT8> data( length );
		if( command == "peek_cpu" )
		{
			for( UINT32 i = 0; i < length; i++ )
			{
				data[ i ] = cpuMemory.ReadByte( static_cast<UINT16>( address + i ));
			}
		}
		else if( command == "peek_vram" )
		{
			UINT8 *vram = computer->GetVideoMemory( );
			for( UINT32 i = 0; i < length; i++ )
			{
				data[ i ] = vram[ address + i ];
			}
		}
		else
		{
			for( UINT32 i = 0; i < length; i++ )
			{
				data[ i ] = gplMemory.ReadByte( static_cast<UINT16>( address + i ));
			}
		}

		std::cout << "OK " << HexDump( data.data( ), data.size( )) << '\n';
		return true;
	}

	if(( command == "poke_cpu" ) || ( command == "poke_vram" ) || ( command == "poke_grom" ))
	{
		UINT32 address;
		if( ReadUnsigned( stream, address ) == false )
		{
			std::cout << "ERR usage: " << command << " <address> <byte0> [byte1 ...]\n";
			return true;
		}

		std::vector<UINT8> values;
		if( ReadByteList( stream, values ) == false )
		{
			std::cout << "ERR invalid byte list\n";
			return true;
		}

		UINT32 limit = ( command == "poke_vram" ) ? 0x4000 : 0x10000;
		if( IsValidRange( address, static_cast<UINT32>( values.size( )), limit ) == false )
		{
			std::cout << "ERR invalid range\n";
			return true;
		}

		if( command == "poke_cpu" )
		{
			for( size_t i = 0; i < values.size( ); i++ )
			{
				cpuMemory.WriteByte( static_cast<UINT16>( address + i ), values[ i ] );
			}
		}
		else if( command == "poke_vram" )
		{
			UINT8 *vram = computer->GetVideoMemory( );
			for( size_t i = 0; i < values.size( ); i++ )
			{
				vram[ address + i ] = values[ i ];
			}
		}
		else
		{
			for( size_t i = 0; i < values.size( ); i++ )
			{
				gplMemory.WriteByte( static_cast<UINT16>( address + i ), values[ i ] );
			}
		}

		std::cout << "OK wrote=" << values.size( ) << '\n';
		return true;
	}

	if(( command == "load_image" ) || ( command == "save_image" ))
	{
		std::string image;
		if( !( stream >> image ))
		{
			std::cout << "ERR usage: " << command << " <filename>\n";
			return true;
		}

		bool result = ( command == "load_image" ) ? computer->LoadImage( image.c_str( )) : computer->SaveImage( image.c_str( ));
		if( result )
		{
			std::cout << "OK\n";
		}
		else
		{
			std::cout << "ERR " << command << " failed\n";
		}
		return true;
	}

	std::cout << "ERR unknown command\n";
	return true;
}

static void RunHarness( cConsoleTI994A *console, iComputer *computer )
{
	std::cout << "READY\n";
	std::cout.flush( );

	std::string line;
	while( std::getline( std::cin, line ))
	{
		if(( line.empty( ) == false ) && ( line.back( ) == '\r' ))
		{
			line.pop_back( );
		}

		if( RunHarnessCommand( console, computer, line ) == false )
		{
			break;
		}
		std::cout.flush( );
	}
}

int main( int argc, char *argv[] )
{
	FUNCTION_ENTRY( nullptr, "main", true );

	int refreshRate = 60;
	bool useCF7     = true;
	bool useUCSD    = false;
	bool harnessMode = false;

	sOption optList[ ] =
	{
		{  0,  "cf7=*<filename>",     OPT_NONE,                      0,     nullptr,         ParseCF7,       "Use <filename> for CF7+ disk image" },
		{  0,  "console=*<filename>", OPT_NONE,                      0,     nullptr,         ParseConsole,   "Use <filename> for system ROM image" },
		{  0,  "dsk*n=<filename>",    OPT_NONE,                      0,     nullptr,         ParseDisk,      "Use <filename> disk image for DSKn" },
		{  0,  "harness",             OPT_VALUE_SET | OPT_SIZE_BOOL, true,  &harnessMode,    nullptr,        "Enable stdin/stdout harness mode" },
		{  0,  "no-cf7",              OPT_VALUE_SET | OPT_SIZE_BOOL, false, &useCF7,         nullptr,        "Disable CF7+ disk support" },
		{  0,  "NTSC",                OPT_VALUE_SET | OPT_SIZE_INT,  60,    &refreshRate,    nullptr,        "Emulate a NTSC display (60Hz)" },
		{  0,  "PAL",                 OPT_VALUE_SET | OPT_SIZE_INT,  50,    &refreshRate,    nullptr,        "Emulate a PAL display (50Hz)" },
		{  0,  "ucsd",                OPT_VALUE_SET | OPT_SIZE_BOOL, true,  &useUCSD,        nullptr,        "Enable the UCSD p-System device if present" },
		{ 'v', "verbose*=n",          OPT_VALUE_PARSE_INT,           1,     &verbose,        nullptr,        "Display extra information" },
	};

	std::string ctgFile;
	std::string imgFile;

	int index = 1;

	bool isValid = true;

	while( index < argc )
	{
		int newIndex = ParseArgs( index, argc, argv, SIZE( optList ), optList );

		if( index == newIndex )
		{
			if( IsType( argv[ index ], ".ctg" ))
			{
				std::string filename = LocateFile( "cartridges", argv[ index ] );
				if( !filename.empty( ))
				{
					ctgFile = filename;
				}
				else
				{
					isValid = false;
					fprintf( stderr, "Unable to locate cartridge \"%s\"\n", argv[ index ] );
				}
			}
			else if( IsType( argv[ index ], ".img" ))
			{
				std::string filename = LocateFile( ".", argv[ index ] );
				if( !filename.empty( ))
				{
					isValid = true;
					imgFile = filename;
				}
				else
				{
					isValid = false;
					fprintf( stderr, "Unable to locate image \"%s\"\n", argv[ index ] );
				}
			}
			else
			{
				isValid = false;
				fprintf( stderr, "Unrecognized argument \"%s\"\n", argv[ index ] );
			}

			index++;
		}
		else
		{
			index = newIndex;
		}
	}

	if( isValid == false )
	{
		return 0;
	}

	SaveConsoleSettings( );

	if( harnessMode == false )
	{
		HideCursor( );
		ClearScreen( );
	}

	cRefPtr<cCartridge> consoleROM = consoleFile.empty( ) ? nullptr : new cCartridge( consoleFile );

	cRefPtr<cTMS9918A> vdp = new cConsoleTMS9918A( refreshRate );

	cRefPtr<iComputer> computer = new cConsoleTI994A( consoleROM, vdp );

	if( auto console = computer->GetConsole( ))
	{
		if( verbose >= 2 )
		{
			fprintf( stdout, "Using system ROM \"%s\" - \"%s\"\n", console->GetFileName( ), console->GetTitle( ));
		}
	}
	else
	{
		fprintf( stderr, "Unable to locate console ROMs!\n" );
		return -1;
	}

	LoadDevices( computer, [=]( auto name )
	{
		if( strcmp( name, "cf7+.ctg" ) == 0 ) return useCF7;
		if( strcmp( name, "ti-pcard.ctg" ) == 0 ) return useUCSD;
		return true;
	});

	if( !ctgFile.empty( ))
	{
		cRefPtr<cCartridge> ctg = new cCartridge( ctgFile );
		if( verbose >= 1 )
		{
			fprintf( stdout, "Loading cartridge \"%s\" (%s)\n", ctg->GetFileName( ), ctg->GetTitle( ));
		}
		computer->InsertCartridge( ctg );
	}

	if( !imgFile.empty( ))
	{
		if( verbose >= 1 )
		{
			fprintf( stdout, "Loading image \"%s\"\n", imgFile.c_str( ));
		}
		computer->LoadImage( imgFile.c_str( ));
	}

	if( harnessMode )
	{
		cConsoleTI994A *console = dynamic_cast<cConsoleTI994A *>( computer.get( ));
		if( console == nullptr )
		{
			fprintf( stderr, "Harness mode requires cConsoleTI994A\n" );
			RestoreConsoleSettings( );
			return -1;
		}

		RunHarness( console, computer.get( ));

		RestoreConsoleSettings( );
	}
	else
	{
		computer->Run( );

		ClearScreen( );
		ShowCursor( );

		RestoreConsoleSettings( );
	}

	return 0;
}
