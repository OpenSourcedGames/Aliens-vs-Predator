/* [Claude 16/12/2026] operator new de diagnostico para o Switch.
 *
 * Com -fno-exceptions, um new que falha chama std::terminate -> abort. Rodando como applet
 * (Album), esse abort derrubou o console no teste do usuario. Aqui a falta de memoria vira uma
 * linha no log (tamanho pedido e uso do heap) seguida de uma saida limpa para o Homebrew Menu.
 */
#include <cstdlib>
#include <cstddef>
#include <new>

#include "diag.h"

extern "C" void avp_diag_out_of_memory(const char *what, std::size_t bytes);

static void *diag_alloc(std::size_t n, const char *what)
{
	void *p = std::malloc(n ? n : 1);
	if (p == nullptr)
		avp_diag_out_of_memory(what, n);
	return p;
}

void *operator new(std::size_t n) { return diag_alloc(n, "new"); }
void *operator new[](std::size_t n) { return diag_alloc(n, "new[]"); }
void *operator new(std::size_t n, const std::nothrow_t &) noexcept { return std::malloc(n ? n : 1); }
void *operator new[](std::size_t n, const std::nothrow_t &) noexcept { return std::malloc(n ? n : 1); }

void operator delete(void *p) noexcept { std::free(p); }
void operator delete[](void *p) noexcept { std::free(p); }
void operator delete(void *p, std::size_t) noexcept { std::free(p); }
void operator delete[](void *p, std::size_t) noexcept { std::free(p); }
