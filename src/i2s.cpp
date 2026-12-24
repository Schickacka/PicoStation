#include "i2s.h"

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#include <algorithm>
#include <array>

#include "cmd.h"
#include "directory_listing.h"
#include "disc_image.h"
#include "drive_mechanics.h"
#include "ff.h"
#include "global.h"
#include "hardware/pio.h"
#include "logging.h"
#include "main.pio.h"
#include "modchip.h"
#include "pico/stdlib.h"
#include "pico_audio.h"
#include "picostation.h"
#include "pseudo_atomics.h"
#include "status_led.h"
#include "subq.h"
#include "values.h"
#include "listingBuilder.h"

#if DEBUG_I2S
#define DEBUG_PRINT printf
#else
#define DEBUG_PRINT(...) while (0)
#endif

pseudoatomic<picostation::FileListingStates> needFileCheckAction;
pseudoatomic<int> listReadyState;
pseudoatomic<int> g_entryOffset;
pseudoatomic<uint32_t> picostation::g_fileCmdSeq;
pseudoatomic<picostation::MenuDataKind> picostation::g_readyDataKind;

pseudoatomic<picostation::DiscImage::DataLocation> s_dataLocation;

static uint16_t *generateScramblingLUT()
{
    static uint16_t ScramblingLUT[1176] = {0};
    int shift = 1;
	
	for (int i = 0; i < 6; i++)
	{
		ScramblingLUT[i] = 0;
	}
	
    for (size_t i = 6; i < 1176; i++)
    {
        uint8_t upper = shift & 0xFF;
        for (size_t j = 0; j < 8; j++)
        {
            unsigned bit = ((shift & 1) ^ ((shift & 2) >> 1)) << 15;
            shift = (bit | shift) >> 1;
        }

        uint8_t lower = shift & 0xFF;

        ScramblingLUT[i] = (lower << 8) | upper;

        for (size_t j = 0; j < 8; j++)
        {
            unsigned bit = ((shift & 1) ^ ((shift & 2) >> 1)) << 15;
            shift = (bit | shift) >> 1;
        }
    }

    return ScramblingLUT;
}

int picostation::I2S::initDMA(const volatile void *read_addr, unsigned int transfer_count)
{
    int channel = dma_claim_unused_channel(true);
    dma_channel_config c = dma_channel_get_default_config(channel);
    channel_config_set_read_increment(&c, true);
    channel_config_set_write_increment(&c, false);
    channel_config_set_transfer_data_size(&c, DMA_SIZE_32);
    const unsigned int i2sDREQ = PIOInstance::I2S_DATA == pio0 ? DREQ_PIO0_TX0 : DREQ_PIO1_TX0;
    channel_config_set_dreq(&c, i2sDREQ);
    dma_channel_configure(channel, &c, &PIOInstance::I2S_DATA->txf[SM::I2S_DATA], read_addr, transfer_count, false);

    return channel;
}

static bool __time_critical_func(commitMenuTransition)(const uint32_t cmdSeq, picostation::FileListingStates nextState)
{
    const uint32_t irq = picostation::lockFileCmd();
    const bool ok = (picostation::g_fileCmdSeq.Load() == cmdSeq);
    if (ok)
    {
        needFileCheckAction = nextState;
    }
    picostation::unlockFileCmd(irq);
    return ok;
}

static bool __time_critical_func(commitMenuReady)(const uint32_t cmdSeq, picostation::MenuDataKind kind, const bool setProcessFiles, int *lastSectorPtr)
{
    const uint32_t irq = picostation::lockFileCmd();
    const bool ok = (picostation::g_fileCmdSeq.Load() == cmdSeq);
    if (ok)
    {
        picostation::g_readyDataKind = kind;
        if (setProcessFiles)
        {
            needFileCheckAction = picostation::FileListingStates::PROCESS_FILES;
        }
        listReadyState = 1;
    }
    picostation::unlockFileCmd(irq);
    if (ok && lastSectorPtr)
    {
        *lastSectorPtr = -1;
    }
    return ok;
}

[[noreturn]] void __time_critical_func(picostation::I2S::start)(MechCommand &mechCommand)
{
    picostation::ModChip modChip;
    static uint32_t pioSamples[CACHED_SECS][1176];
    static uint16_t *cdScramblingLUT = generateScramblingLUT();

    static uint8_t bufferForDMA = 1;
    static uint8_t bufferForSDRead = 0;
    static int currentSector = -1;
    lastSector = -1;
    m_sectorSending = -1;
    m_lastSectorTime = 0;
    static uint32_t loadedImageIndex = 0;
    static uint16_t img_count;
    static bool sdEjectedForLid = false;
    static uint64_t lidOpenSinceUs = 0;
    static uint64_t lidClosedSinceUs = 0;
    static bool remountDoneByLid = false;

    needFileCheckAction = picostation::FileListingStates::IDLE;
    listReadyState = 0;
    picostation::g_fileCmdSeq = 0;
    picostation::g_readyDataKind = picostation::MenuDataKind::NONE;
    g_entryOffset = 0;
    s_dataLocation = picostation::DiscImage::DataLocation::RAM;
    
    m_ppVideoMounted = false;
    menu_active = true;
    s_doorPending = false;
    
    reinitI2S();
    g_picoAudio.setScratchArena(&pioSamples[2][0], (CACHED_SECS - 2u) * sizeof(pioSamples[0]));
	
    dmaChannel = initDMA(pioSamples[0], 1176);

    g_coreReady[1] = true;          // Core 1 is ready
    while (!g_coreReady[0].Load())  // Wait for Core 0 to be ready
    {
        tight_loop_contents();
    }

    modChip.init();

#if DEBUG_I2S
    uint64_t startTime;
    uint64_t endTime;
#endif

    g_discImage.makeDummyCue();
	
    // this need to be moved to diskimage
    picostation::DirectoryListing::init();
    picostation::DirectoryListing::getDirectoryEntries(0);

    uint32_t lastMenuCmdSeq = picostation::g_fileCmdSeq.Load();

    while (true)
    {
        if (picostation::g_ioQuiesce)
        {
            picostation::g_ioIdleAck = true;
            __dmb();
            tight_loop_contents();
            continue;
        }
        picostation::g_ioIdleAck = false;
        picostation::StatusLed::tick();

        // Non-blocking lid hot-swap state machine (PicoMenu, PicoPlayer music/video)
        {
            const uint64_t nowUs = time_us_64();
            const bool hotswapAllowed = (menu_active || g_picoAudio.isActive() || m_ppVideoMounted || sdEjectedForLid);
            if (!hotswapAllowed)
            {
                lidOpenSinceUs = 0;
                lidClosedSinceUs = 0;
            }
            else
            {
                const bool rawOpen = (gpio_get(Pin::DOOR) != 0);
                if (!sdEjectedForLid)
                {
                    if (rawOpen)
                    {
                        if (lidOpenSinceUs == 0)
                        {
                            lidOpenSinceUs = nowUs;
                        }
                        else if ((nowUs - lidOpenSinceUs) >= 50000ull)
                        {
                            picostation::cancelSubqAlarm();
                            mechCommand.cancelSoct();
                            g_picoAudio.deactivate();
                            g_discImage.unload();
                            g_discImage.makeDummyCue();
                            m_ppVideoMounted = false;
                            s_dataLocation = picostation::DiscImage::DataLocation::RAM;
                            menu_active = true;
                            s_doorPending = false;
                            {
                                const uint32_t irq = picostation::lockFileCmd();
                                needFileCheckAction = picostation::FileListingStates::IDLE;
                                picostation::g_readyDataKind = picostation::MenuDataKind::NONE;
                                listReadyState = 0;
                                picostation::g_fileCmdSeq = picostation::g_fileCmdSeq.Load() + 1u;
                                picostation::unlockFileCmd(irq);
                            }
                            picostation::DirectoryListing::unmount();
                            picostation::StatusLed::clear(picostation::StatusLedError::SD_MOUNT_FAIL);
                            g_targetPlaybackSpeed = 1;
                            g_audioCtrlMode = audioControlModes::NORMAL;
                            g_audioMuted = false;
                            g_audioAttenuated = false;
                            g_discImage.resetAudioPeak();
                            reinitI2S();
                            bufferForDMA = 0;
                            bufferForSDRead = 1;
                            lastSector = -1;
                            for (int i = 0; i < CACHED_SECS; i++)
                            {
                                loadedSector[i] = -1;
                            }
                            g_entryOffset = 0;
                            g_driveMechanics.resetDrive();
                            g_discImage.set_skip_bootsector(false);
                            g_discImage.set_skip_edc(false);
                            mechCommand.resetBootSectorPattern();
                            modChip.reset();
                            sdEjectedForLid = true;
                            lidOpenSinceUs = 0;
                            lidClosedSinceUs = 0;
                            remountDoneByLid = false;
                            continue;
                        }
                    }
                    else
                    {
                        lidOpenSinceUs = 0;
                    }
                }
                if (sdEjectedForLid)
                {
                    s_doorPending = false;
                    if (rawOpen)
                    {
                        lidClosedSinceUs = 0;
                    }
                    else
                    {
                        if (lidClosedSinceUs == 0)
                        {
                            lidClosedSinceUs = nowUs;
                        }
                        else if ((nowUs - lidClosedSinceUs) >= 250000ull)
                        {
                            const bool remountOk = picostation::DirectoryListing::remount();
                            picostation::DirectoryListing::getDirectoryEntries(0);
                            sdEjectedForLid = false;
                            lidOpenSinceUs = 0;
                            lidClosedSinceUs = 0;
                            remountDoneByLid = remountOk;
                            s_doorPending = false;
                            lastSector = -1;
                        }
                    }
                }
            }
        }

        // Sector could change during the loop, so we need to keep track of it
        currentSector = g_driveMechanics.getSector();
        
        modChip.sendLicenseString(currentSector, mechCommand);

        // Whenever Core 0 latches a new menu command (GET_NEXT_CONTENTS, GET_COVER,
        // GET_SYSINFO, NONE, etc.), immediately invalidate lastSector so a PS1 drive
        // parked at the same virtual LBA (4750/4810/4850) NEVER re-reads the previous
        // page or previous cover from pioSamples!
        if (menu_active)
        {
            const uint32_t curCmdSeq = picostation::g_fileCmdSeq.Load();
            if (curCmdSeq != lastMenuCmdSeq)
            {
                lastMenuCmdSeq = curCmdSeq;
                lastSector = -1;
            }
        }
		
		if (needFileCheckAction.Load() == picostation::FileListingStates::PP_EXIT)
		{
			picostation::cancelSubqAlarm();
			mechCommand.cancelSoct();
			g_picoAudio.deactivate();
			g_discImage.unload();
			g_discImage.makeDummyCue();
			m_ppVideoMounted = false;
			s_dataLocation = picostation::DiscImage::DataLocation::RAM;
			menu_active = true;
			s_doorPending = false;
			{
				const uint32_t irq = picostation::lockFileCmd();
				needFileCheckAction = picostation::FileListingStates::IDLE;
				picostation::g_readyDataKind = picostation::MenuDataKind::NONE;
				listReadyState = 0;
				picostation::unlockFileCmd(irq);
			}
			g_targetPlaybackSpeed = 1;
			g_audioCtrlMode = audioControlModes::NORMAL;
			g_audioMuted = false;
			g_audioAttenuated = false;
			g_discImage.resetAudioPeak();
			reinitI2S();
			bufferForDMA = 0;
			bufferForSDRead = 1;
			lastSector = -1;
			for (int i = 0; i < CACHED_SECS; i++)
			{
				loadedSector[i] = -1;
			}
			g_entryOffset = 0;
			g_driveMechanics.resetDrive();
			g_discImage.set_skip_bootsector(false);
			g_discImage.set_skip_edc(false);
			mechCommand.resetBootSectorPattern();
			modChip.reset();
			picostation::DirectoryListing::gotoRoot();
			continue;
		}

		if (needFileCheckAction.Load() == picostation::FileListingStates::SD_REMOUNT && !menu_active)
		{
			uint32_t cmdSeq;
			uint32_t cmdArg;
			{
				const uint32_t irq = picostation::lockFileCmd();
				cmdSeq = picostation::g_fileCmdSeq.Load();
				cmdArg = g_fileArg.Load();
				picostation::unlockFileCmd(irq);
			}
			if ((cmdArg & 1u) != 0u)
			{
				if (!remountDoneByLid)
				{
					picostation::cancelSubqAlarm();
					mechCommand.cancelSoct();
					g_picoAudio.deactivate();
					g_discImage.unload();
					g_discImage.makeDummyCue();
					m_ppVideoMounted = false;
					s_dataLocation = picostation::DiscImage::DataLocation::RAM;
					menu_active = true;
					s_doorPending = false;
					{
						const uint32_t irq = picostation::lockFileCmd();
						needFileCheckAction = picostation::FileListingStates::IDLE;
						picostation::g_readyDataKind = picostation::MenuDataKind::NONE;
						listReadyState = 0;
						picostation::unlockFileCmd(irq);
					}
					g_targetPlaybackSpeed = 1;
					g_audioCtrlMode = audioControlModes::NORMAL;
					g_audioMuted = false;
					g_audioAttenuated = false;
					g_discImage.resetAudioPeak();
					picostation::DirectoryListing::remount();
					picostation::DirectoryListing::getDirectoryEntries(0);
					reinitI2S();
					bufferForDMA = 0;
					bufferForSDRead = 1;
					lastSector = -1;
					for (int i = 0; i < CACHED_SECS; i++)
					{
						loadedSector[i] = -1;
					}
					g_entryOffset = 0;
					g_driveMechanics.resetDrive();
					g_discImage.set_skip_bootsector(false);
					g_discImage.set_skip_edc(false);
					mechCommand.resetBootSectorPattern();
					modChip.reset();
				}
				else
				{
					picostation::DirectoryListing::getDirectoryEntries(0);
				}
				remountDoneByLid = false;
			}
			/* Unmount without first unloading the game/audio/video and
			 * returning to menu_active is intentionally ignored here. */
			if ((cmdArg & 1u) != 0u)
			{
				commitMenuReady(cmdSeq, picostation::MenuDataKind::LISTING, true, &lastSector);
			}
			else
			{
				commitMenuReady(cmdSeq, picostation::MenuDataKind::NONE, true, &lastSector);
			}
			continue;
		}
		
		if (menu_active && !sdEjectedForLid)
		{
			picostation::FileListingStates pendingAction;
			uint32_t cmdSeq;
			uint32_t cmdArg;
			{
				const uint32_t irq = picostation::lockFileCmd();
				pendingAction = needFileCheckAction.Load();
				cmdSeq = picostation::g_fileCmdSeq.Load();
				cmdArg = g_fileArg.Load();
				picostation::unlockFileCmd(irq);
			}

			
			if (pendingAction != picostation::FileListingStates::IDLE)
			switch (pendingAction)
			{
				case picostation::FileListingStates::GOTO_ROOT:
				{
					//printf("Processing GOTO_ROOT\n");
					picostation::DirectoryListing::gotoRoot();
					g_entryOffset = 0;
					commitMenuTransition(cmdSeq, picostation::FileListingStates::PROCESS_FILES);
					break;
				}
				
				case picostation::FileListingStates::GOTO_PARENT:
				{
					//printf("Processing GOTO_PARENT\n");
					picostation::DirectoryListing::gotoParentDirectory();
					g_entryOffset = 0;
					commitMenuTransition(cmdSeq, picostation::FileListingStates::PROCESS_FILES);
					break;
				}
				
				case picostation::FileListingStates::GOTO_DIRECTORY:
				{
					//printf("Processing GOTO_DIRECTORY %i\n", cmdArg);
					picostation::DirectoryListing::gotoDirectory(cmdArg);
					g_entryOffset = 0;
					commitMenuTransition(cmdSeq, picostation::FileListingStates::PROCESS_FILES);
					break;
				}
				
				case picostation::FileListingStates::GET_NEXT_CONTENTS:
				{
					//printf("Processing GET_NEXT_CONTENTS\n");
					g_entryOffset = static_cast<int>(cmdArg);
					commitMenuTransition(cmdSeq, picostation::FileListingStates::PROCESS_FILES);
					break;
				}
				
				case picostation::FileListingStates::MOUNT_FILE:
				case picostation::FileListingStates::MOUNT_LASTGAME:
				{
					const bool mountLast = (pendingAction == picostation::FileListingStates::MOUNT_LASTGAME);
					const bool skipSaveLast = (!mountLast) && ((cmdArg & 0x8000u) != 0u);
					const uint8_t bootMode = (!mountLast) ? static_cast<uint8_t>((cmdArg >> 13) & 3u) : 0u;
					m_ppVideoMounted = skipSaveLast;
					remountDoneByLid = false;
					picostation::cancelSubqAlarm();
					mechCommand.cancelSoct();
					g_picoAudio.deactivate();
					s_dataLocation = picostation::DiscImage::DataLocation::SDCard;
					char filePath[c_maxFilePathLength + 1];
					bool gotPath = false;
					if (mountLast)
					{
						loadedImageIndex = 0;
						img_count = 0;
						gotPath = picostation::DirectoryListing::loadLastGamePath(filePath, sizeof(filePath));
					}
					else
					{
						loadedImageIndex = (cmdArg & 0x1FFFu);
						img_count = DirectoryListing::getDirectoryEntriesCount();
						gotPath = picostation::DirectoryListing::getPath(loadedImageIndex, filePath);
					}
					const bool mounted = gotPath && (FR_OK == g_discImage.load(filePath));

					{
						const uint32_t irq = picostation::lockFileCmd();
						needFileCheckAction = picostation::FileListingStates::IDLE;
						picostation::g_readyDataKind = picostation::MenuDataKind::NONE;
						listReadyState = 0;
						picostation::unlockFileCmd(irq);
					}

					if (!mounted)
					{
						m_ppVideoMounted = false;
						DEBUG_PRINT("mount failed: %s\n", gotPath ? filePath : "(invalid path)");
						picostation::StatusLed::report(picostation::StatusLedError::IMAGE_MOUNT_FAIL);
						if (mountLast)
						{
							picostation::DirectoryListing::clearLastGame();
						}

						// Stay in the menu instead of pretending a broken image
						// was mounted and then hanging on the first sector read.
						picostation::cancelSubqAlarm();
						mechCommand.cancelSoct();
						g_discImage.unload();
						g_discImage.makeDummyCue();
						s_dataLocation = picostation::DiscImage::DataLocation::RAM;
						menu_active = true;
						s_doorPending = false;
						reinitI2S();
						lastSector = -1;
						g_driveMechanics.resetDrive();
						g_discImage.set_skip_bootsector(false);
						mechCommand.resetBootSectorPattern();
						modChip.reset();
						continue;
					}

					if (!mountLast && !skipSaveLast)
					{
						uint8_t cheatSnap[16] = {0};
						if (bootMode == 2u)
						{
							const uint32_t cheatIrq = picostation::lockFileCmd();
							memcpy(cheatSnap, picostation::g_lastCheatMask, 16);
							picostation::unlockFileCmd(cheatIrq);
						}
						picostation::DirectoryListing::saveLastGame(
							filePath, bootMode,
							(bootMode == 2u) ? cheatSnap : nullptr);
					}

					//printf("image cue name:%s\n", filePath);
					picostation::cancelSubqAlarm();
					mechCommand.cancelSoct();
					g_targetPlaybackSpeed = 1;
					g_audioCtrlMode = audioControlModes::NORMAL;
					g_audioMuted = false;
					g_audioAttenuated = false;
					g_discImage.resetAudioPeak();
					menu_active = false;
					s_doorPending = false;
					reinitI2S();
					lastSector = -1;
					g_driveMechanics.resetDrive();
					// Reset per-game flags to defaults before the menu's post-mount
					// EXTENDED commands (case 9) apply any user overrides.
					g_discImage.set_skip_bootsector(false);
					g_discImage.set_skip_edc(false);
					mechCommand.resetBootSectorPattern();
					modChip.reset();

					continue;
					break;
				}
				
				case picostation::FileListingStates::PROCESS_FILES:
				{
					if (!listReadyState.Load())
					{
						picostation::DirectoryListing::getDirectoryEntries(g_entryOffset.Load());
						commitMenuReady(cmdSeq, picostation::MenuDataKind::LISTING, false, &lastSector);
					}
					break;
				}
				
				case picostation::FileListingStates::GET_COVER:
				{
					if (!listReadyState.Load())
					{
						picostation::DirectoryListing::openCover(cmdArg);
						commitMenuReady(cmdSeq, picostation::MenuDataKind::COVER, true, &lastSector);
					}
					break;
				}
				
				case picostation::FileListingStates::GET_CFG:
				{
					if (!listReadyState.Load())
					{
						picostation::DirectoryListing::openCfg();
						commitMenuReady(cmdSeq, picostation::MenuDataKind::CFG, true, &lastSector);
					}
					break;
				}

				case picostation::FileListingStates::GET_BG:
				{
					if (!listReadyState.Load())
					{
						picostation::DirectoryListing::openBg();
						commitMenuReady(cmdSeq, picostation::MenuDataKind::BG, true, &lastSector);
					}
					break;
				}

				case picostation::FileListingStates::GET_CHEAT:
				{
					if (!listReadyState.Load())
					{
						picostation::DirectoryListing::openCheat(cmdArg);
						commitMenuReady(cmdSeq, picostation::MenuDataKind::CHEAT, true, &lastSector);
					}
					break;
				}

				case picostation::FileListingStates::GET_SYSINFO:
				{
					if (!listReadyState.Load())
					{
						picostation::DirectoryListing::openSysInfo();
						commitMenuReady(cmdSeq, picostation::MenuDataKind::SYSINFO, true, &lastSector);
					}
					break;
				}

				case picostation::FileListingStates::SAVE_CFG:
				{
					// Exclusive Core-1 SD access; quiesced above. Atomic config.ini write.
					picostation::DirectoryListing::saveCfg();
					commitMenuReady(cmdSeq, picostation::MenuDataKind::NONE, true, &lastSector);
					break;
				}

				case picostation::FileListingStates::GET_LASTGAME:
				{
					if (!listReadyState.Load())
					{
						picostation::DirectoryListing::openLastGame();
						commitMenuReady(cmdSeq, picostation::MenuDataKind::LASTGAME, true, &lastSector);
					}
					break;
				}

				case picostation::FileListingStates::PP_SCAN_SD:
				{
					if (!listReadyState.Load())
					{
						bufferForDMA &= 1u;
						bufferForSDRead = bufferForDMA ^ 1u;
						g_picoAudio.setScratchArena(&pioSamples[2][0], (CACHED_SECS - 2u) * sizeof(pioSamples[0]));
						g_picoAudio.scanFolder();
						commitMenuReady(cmdSeq, picostation::MenuDataKind::PP_META, true, &lastSector);
					}
					break;
				}

				case picostation::FileListingStates::PP_GET_ART:
				{
					if (!listReadyState.Load())
					{
						g_picoAudio.openArt(static_cast<uint16_t>(cmdArg & 0x00FFu));
						commitMenuReady(cmdSeq, picostation::MenuDataKind::PP_ART, true, &lastSector);
					}
					break;
				}

				case picostation::FileListingStates::PP_MOUNT_SD:
				{
					m_ppVideoMounted = false;
					remountDoneByLid = false;
					picostation::cancelSubqAlarm();
					mechCommand.cancelSoct();
					{
						const uint32_t irq = picostation::lockFileCmd();
						needFileCheckAction = picostation::FileListingStates::IDLE;
						picostation::g_readyDataKind = picostation::MenuDataKind::NONE;
						listReadyState = 0;
						picostation::unlockFileCmd(irq);
					}

					// Ping-pong DMA uses only pioSamples[0..1] during PicoPlayer; ArenaState
					// (tracks + FatFS + PlaybackBuffers + Helix) already lives in pioSamples[2..31]!
					reinitI2S();
					bufferForDMA = 0;
					bufferForSDRead = 1;

					if (g_picoAudio.activate())
					{
						c_sectorMax = static_cast<int>(picostation::PicoAudio::kVirtualSingleTrackSectors) + c_leadIn + c_preGap + 150;
						g_targetPlaybackSpeed = 1;
						g_audioCtrlMode = audioControlModes::NORMAL;
						g_audioMuted = false;
						g_audioAttenuated = false;
						g_discImage.resetAudioPeak();
						menu_active = false;
						s_doorPending = false;
						lastSector = -1;
						g_driveMechanics.resetDrive();
						mechCommand.resetBootSectorPattern();
						modChip.reset();
						continue;
					}
					else
					{
						g_picoAudio.deactivate();
						g_discImage.makeDummyCue();
						s_dataLocation = picostation::DiscImage::DataLocation::RAM;
						menu_active = true;
						s_doorPending = false;
						reinitI2S();
						lastSector = -1;
						g_driveMechanics.resetDrive();
						mechCommand.resetBootSectorPattern();
						modChip.reset();
						continue;
					}
					break;
				}

				case picostation::FileListingStates::SD_REMOUNT:
				{
					g_targetPlaybackSpeed = 1;
					g_audioCtrlMode = audioControlModes::NORMAL;
					g_audioMuted = false;
					g_audioAttenuated = false;
					g_discImage.resetAudioPeak();
					if ((cmdArg & 1u) == 0u)
					{
						picostation::DirectoryListing::unmount();
					}
					else
					{
						if (!remountDoneByLid)
						{
							picostation::cancelSubqAlarm();
							mechCommand.cancelSoct();
							g_picoAudio.deactivate();
							g_discImage.unload();
							g_discImage.makeDummyCue();
							m_ppVideoMounted = false;
							s_dataLocation = picostation::DiscImage::DataLocation::RAM;
							menu_active = true;
							s_doorPending = false;
							{
								const uint32_t irq = picostation::lockFileCmd();
								needFileCheckAction = picostation::FileListingStates::IDLE;
								picostation::g_readyDataKind = picostation::MenuDataKind::NONE;
								listReadyState = 0;
								picostation::unlockFileCmd(irq);
							}
							picostation::DirectoryListing::remount();
							picostation::DirectoryListing::getDirectoryEntries(0);
							reinitI2S();
							bufferForDMA = 0;
							bufferForSDRead = 1;
							lastSector = -1;
							for (int i = 0; i < CACHED_SECS; i++)
							{
								loadedSector[i] = -1;
							}
							g_entryOffset = 0;
							g_driveMechanics.resetDrive();
							g_discImage.set_skip_bootsector(false);
							g_discImage.set_skip_edc(false);
							mechCommand.resetBootSectorPattern();
							modChip.reset();
						}
						else
						{
							picostation::DirectoryListing::getDirectoryEntries(0);
						}
						remountDoneByLid = false;
					}
					if ((cmdArg & 1u) != 0u)
					{
						commitMenuReady(cmdSeq, picostation::MenuDataKind::LISTING, true, &lastSector);
					}
					else
					{
						commitMenuReady(cmdSeq, picostation::MenuDataKind::NONE, true, &lastSector);
					}
					break;
				}
				
				default:
					break;
			}
		}
		else if (s_doorPending && !menu_active && !g_picoAudio.isActive() && !m_ppVideoMounted)
		{
			s_doorPending = false;

			// Valid indices are 0..img_count-1.
			if (img_count == 0 || ++loadedImageIndex >= img_count)
			{
				loadedImageIndex = 0;
			}
			
			char filePath[c_maxFilePathLength + 1];
			s_dataLocation = picostation::DiscImage::DataLocation::SDCard;
			const bool gotPath = picostation::DirectoryListing::getPath(loadedImageIndex, filePath);
			const bool mounted = gotPath && (FR_OK == g_discImage.load(filePath));

			if (!mounted)
			{
				DEBUG_PRINT("disc change mount failed\n");
				picostation::StatusLed::report(picostation::StatusLedError::IMAGE_MOUNT_FAIL);

				picostation::cancelSubqAlarm();
				mechCommand.cancelSoct();
				g_discImage.unload();
				g_discImage.makeDummyCue();
				s_dataLocation = picostation::DiscImage::DataLocation::RAM;
				menu_active = true;
				needFileCheckAction = picostation::FileListingStates::IDLE;
				reinitI2S();
				g_driveMechanics.resetDrive();
				g_discImage.set_skip_bootsector(false);
				mechCommand.resetBootSectorPattern();
				modChip.reset();
				continue;
			}
			
			picostation::cancelSubqAlarm();
			mechCommand.cancelSoct();
			reinitI2S();
			g_driveMechanics.resetDrive();
			g_discImage.set_skip_bootsector(false);
			mechCommand.resetBootSectorPattern();
			modChip.reset();
		}
		
        // Data sent via DMA, load the next sector (never hammer SD while slewing)
        if (currentSector != lastSector && currentSector >= 4503 && currentSector < c_sectorMax &&
            g_driveMechanics.isSledStopped())
        {
			if (!menu_active && !g_picoAudio.isActive())
			{
				for (int i = 0; i < CACHED_SECS; i++)
				{
					if (loadedSector[i] == currentSector)
					{
						// already in cache
						bufferForDMA = i;
						lastSector = currentSector;
#if DEBUG_I2S0
						DEBUG_PRINT("sector %d in cache\n", currentSector);
#endif
						goto continue_transfer;
					}
				}
			}
			
			{
				const uint8_t ringMask = (menu_active || g_picoAudio.isActive()) ? 1u : (CACHED_SECS - 1u);
				bufferForDMA &= ringMask;
				bufferForSDRead &= ringMask;
				while (bufferForSDRead == bufferForDMA)
				{
					++bufferForSDRead &= ringMask;
				}
			}
			
			bool serveMenuVirtual = false;
			bool sectorReadOk = true;  // menu-virtual and PicoAudio paths are not SD-cached reads
			picostation::MenuDataKind readyKind = picostation::MenuDataKind::NONE;
			if (menu_active)
			{
				const uint32_t irq = picostation::lockFileCmd();
				if (needFileCheckAction.Load() == picostation::FileListingStates::PROCESS_FILES && listReadyState.Load())
				{
					serveMenuVirtual = true;
					readyKind = picostation::g_readyDataKind.Load();
				}
				picostation::unlockFileCmd(irq);
			}

			if (serveMenuVirtual)
			{
				if (currentSector == 4750 && readyKind == picostation::MenuDataKind::LISTING)
				{
					g_discImage.buildSector(currentSector - c_leadIn, pioSamples[bufferForSDRead], picostation::DirectoryListing::getFileListingData(), cdScramblingLUT);
				}
				else if (currentSector == 4800 && readyKind == picostation::MenuDataKind::CFG)
				{
					g_discImage.buildSector(currentSector - c_leadIn, pioSamples[bufferForSDRead], picostation::DirectoryListing::readCfg(), cdScramblingLUT);
				}
				else if (currentSector == 4810 && readyKind == picostation::MenuDataKind::SYSINFO)
				{
					g_discImage.buildSector(currentSector - c_leadIn, pioSamples[bufferForSDRead], picostation::DirectoryListing::readSysInfo(), cdScramblingLUT);
				}
				else if (currentSector == 4815 && readyKind == picostation::MenuDataKind::LASTGAME)
				{
					g_discImage.buildSector(currentSector - c_leadIn, pioSamples[bufferForSDRead], picostation::DirectoryListing::readLastGame(), cdScramblingLUT);
				}
				else if (currentSector >= 4850 && currentSector < 4858 && readyKind == picostation::MenuDataKind::COVER)
				{
					g_discImage.buildSector(currentSector - c_leadIn, pioSamples[bufferForSDRead], picostation::DirectoryListing::readCover(currentSector - 4850), cdScramblingLUT);
				}
				else if (currentSector >= 4900 && currentSector < 4903 && readyKind == picostation::MenuDataKind::CHEAT)
				{
					g_discImage.buildSector(currentSector - c_leadIn, pioSamples[bufferForSDRead], picostation::DirectoryListing::readCheat(currentSector - 4900), cdScramblingLUT);
				}
				else if (currentSector >= 4950 && currentSector < 4984 && readyKind == picostation::MenuDataKind::BG)
				{
					g_discImage.buildSector(currentSector - c_leadIn, pioSamples[bufferForSDRead], picostation::DirectoryListing::readBg(currentSector - 4950), cdScramblingLUT);
				}
				else if (currentSector >= 5000 && currentSector < 5010 && readyKind == picostation::MenuDataKind::PP_META)
				{
					g_discImage.buildSector(currentSector - c_leadIn, pioSamples[bufferForSDRead], g_picoAudio.getMetaBuffer(currentSector - 5000), cdScramblingLUT);
				}
				else if (currentSector >= 5010 && currentSector < 5018 && readyKind == picostation::MenuDataKind::PP_ART)
				{
					g_discImage.buildSector(currentSector - c_leadIn, pioSamples[bufferForSDRead], g_picoAudio.readArtPart(currentSector - 5010), cdScramblingLUT);
				}
				else
				{
					goto not_menu_request;
				}
			}
			else
			{
not_menu_request:
#if DEBUG_I2S
				startTime = time_us_64();
#endif
				// Load the next sector
				m_sdReadInProgress = true;
				__dmb();
				if (g_picoAudio.isActive())
				{
					g_picoAudio.readSector(pioSamples[bufferForSDRead], currentSector - c_leadIn);
				}
				else
				{
					// S2-M6: a failed SD read must not be cached as valid; the
					// synthesized sector plays once, a revisit retries the read.
					sectorReadOk = g_discImage.readSector(pioSamples[bufferForSDRead], currentSector - c_leadIn, s_dataLocation.Load(), cdScramblingLUT);
				}
				__dmb();
				m_sdReadInProgress = false;
#if DEBUG_I2S
				endTime = time_us_64()-startTime;
				
				if (endTime > 5000)
				{
					DEBUG_PRINT("read time: %lluus (%d)\n", endTime, currentSector);
				}
#endif
			}
			
			loadedSector[bufferForSDRead] = sectorReadOk ? currentSector : -1;
			{
				static uint8_t s_consecutiveSdErrors = 0;
				if (!menu_active && !g_picoAudio.isActive() &&
				    s_dataLocation.Load() == picostation::DiscImage::DataLocation::SDCard)
				{
					if (sectorReadOk)
					{
						s_consecutiveSdErrors = 0;
					}
					else
					{
						if (s_consecutiveSdErrors < 255u)
						{
							s_consecutiveSdErrors++;
						}
						if (s_consecutiveSdErrors >= 3u)
						{
							picostation::DirectoryListing::markSdReadError(true);
						}
						picostation::StatusLed::report(picostation::StatusLedError::SD_READ_ERROR);
					}
				}
				else if (!sectorReadOk && !menu_active && !g_picoAudio.isActive())
				{
					picostation::StatusLed::report(picostation::StatusLedError::SD_READ_ERROR);
				}
			}
			bufferForDMA = bufferForSDRead;
			lastSector = currentSector;
		}

continue_transfer:

        // Start the next transfer if the DMA channel is not busy
        if (!dma_channel_is_busy(dmaChannel) && i2s_state)
        {
			if (currentSector >= 4503 && currentSector < c_sectorMax)
			{
				// Publish timestamp before sector ID so Core 0 never pairs the
				// new sector with the previous sector's timestamp.
				m_lastSectorTime = time_us_64();
				m_sectorSending = loadedSector[bufferForDMA];

				dma_hw->ch[dmaChannel].read_addr = (uint32_t)pioSamples[bufferForDMA];

				// Sync with the I2S clock
				while (gpio_get(Pin::LRCK) == 1)
				{
					tight_loop_contents();
				}

				while (gpio_get(Pin::LRCK) == 0)
				{
					tight_loop_contents();
				}

				dma_channel_start(dmaChannel);
			}
			else if(picostation::g_subqDelay == false)
			{
				m_lastSectorTime = time_us_64();
				m_sectorSending = currentSector;
			}
        }
    }
    __builtin_unreachable();
}
