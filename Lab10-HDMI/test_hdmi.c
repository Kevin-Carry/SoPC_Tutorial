#include <stdio.h>
#include "platform.h"
#include "xparameters.h"
#include "xil_printf.h"
#include "xv_tpg.h"
XV_tpg tpg_inst;
int Status;

int main()
{
    init_platform();
    print("Hello World\n\r");
    /* TPG Initialization */
    Status = XV_tpg_Initialize(&tpg_inst, XPAR_V_TPG_0_BASEADDR);
    if(Status!= XST_SUCCESS)
    {
        xil_printf("TPG configuration failed\r\n");
        return(XST_FAILURE);
    }

    // Set Resolution to 1280x720
    XV_tpg_Set_height(&tpg_inst, 720);
    XV_tpg_Set_width(&tpg_inst, 1280);

    // Set Color Space to RGB
    XV_tpg_Set_colorFormat(&tpg_inst, 0x0);

    //Set pattern to color bar
    XV_tpg_Set_bckgndId(&tpg_inst, XTPG_BKGND_COLOR_BARS);

    //Start the TPG
    XV_tpg_EnableAutoRestart(&tpg_inst);
    XV_tpg_Start(&tpg_inst);
    xil_printf("TPG started!\r\n");

    /* End of TPG code*/
    u32 status = XV_tpg_ReadReg(tpg_inst.Config.BaseAddress, 0x00);
    xil_printf("TPG Status Register (0x00): 0x%08x\r\n", status);
    return 0;

}
