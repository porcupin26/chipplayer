// ChipPlayer: stands in for AtariAudio's YM2149. It makes no sound, but tells somebody what is written to it.
#pragma once
#include <stdint.h>

class Ym2149c
{
public:
	struct Listener
	{
		virtual ~Listener() = default;
		virtual void Wrote(int reg, uint8_t value) = 0;	// 16 and on: the tone of voice 0 and on starts its wave anew ("square-sync")
	};
	Listener* m_listener = nullptr;

	void Reset()
	{
		for (int r = 0; r < 16; r++)
			m_regs[r] = 0;
		m_regs[7] = 0x3f;
		m_selectedReg = 0;
		m_insideTimerIrq = false;
		for (int v = 0; v < 3; v++)
			m_edgeNeedReset[v] = false;
	}
	void WritePort(uint8_t port, uint8_t value)
	{
		if (0 == (port & 2))
		{
			m_selectedReg = value;
			return;
		}
		if (m_selectedReg >= 14)
			return;
		static const uint8_t regMask[14] = { 0xff,0x0f,0xff,0x0f,0xff,0x0f,0x1f,0x3f,0x1f,0x1f,0x1f,0xff,0xff,0x0f };
		const int reg = m_selectedReg;
		m_regs[reg] = value & regMask[reg];
		if (m_listener)
			m_listener->Wrote(reg, m_regs[reg]);
		if (reg < 6 && m_insideTimerIrq && ((m_regs[reg | 1] << 8) | m_regs[reg & 6]) <= 1)
			m_edgeNeedReset[reg >> 1] = true;
	}
	uint8_t ReadPort(uint8_t port) const { return (port & 2) ? 0xff : m_regs[m_selectedReg & 15]; }
	void InsideTimerIrq(bool inside)
	{
		for (int v = 0; v < 3 && !inside; v++)
		{
			if (m_edgeNeedReset[v] && m_listener)
				m_listener->Wrote(16 + v, 0);
			m_edgeNeedReset[v] = false;
		}
		m_insideTimerIrq = inside;
	}

private:
	uint8_t	m_selectedReg;
	uint8_t	m_regs[16];
	bool	m_insideTimerIrq;
	bool	m_edgeNeedReset[3];
};
